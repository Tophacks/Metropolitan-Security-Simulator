# SPDX-License-Identifier: Apache-2.0
"""Optional on-foot preview using the official CARLA 1.0 runtime.

No extracted/redistributed CARLA content, no changes to the C++ simulation.
Run only against a dedicated localhost CARLA server. Smoke mode requires
actual Town12, both official police actors, and observed physical movement.
"""
from __future__ import annotations

import argparse
from contextlib import contextmanager
import json
import math
from pathlib import Path
import queue
import sys
import time

OFFICERS = {"female": "walker.pedestrian.0020", "male": "walker.pedestrian.0031"}
MAP = 'Town12'


def basename(path):
    return path.rstrip('/').split('/')[-1]


def town12(client, load):
    world = client.get_world()
    if basename(world.get_map().name) == MAP:
        return world
    if not load:
        raise RuntimeError("Server is not running Town12. Restart it or use --load-town12 on a dedicated server.")
    matches = [m for m in client.get_available_maps() if basename(m) == MAP]
    if len(matches) != 1:
        raise RuntimeError(f"Expected exactly one {MAP}; found {matches}")
    world = client.load_world(matches[0])
    if basename(world.get_map().name) != MAP:
        raise RuntimeError("Server did not load Town12")
    return world


def blueprint_ids(world):
    ids = {b.id for b in world.get_blueprint_library()}
    missing = set(OFFICERS.values()) - ids
    if missing:
        raise RuntimeError("Missing exact expected police blueprints: " + ", ".join(sorted(missing)))
    return ids


def spawn_officer(carla, world, kind):
    name = OFFICERS[kind]
    bp = world.get_blueprint_library().find(name)
    if bp.has_attribute('role_name'):
        bp.set_attribute('role_name', 'metrosim-town12-preview')
    if bp.has_attribute('is_invincible'):
        bp.set_attribute('is_invincible', 'false')
    for _ in range(40):
        point = world.get_random_location_from_navigation()
        if point is None:
            continue
        point.z += 0.2
        actor = world.try_spawn_actor(bp, carla.Transform(point))
        if actor is not None:
            if actor.type_id != name:
                actor.destroy()
                raise RuntimeError("Spawned actor's type differs from the requested police model")
            return actor
    raise RuntimeError(f"No valid navigation spawn for {name} in Town12")


@contextmanager
def session(world, headless):
    # Never take over an existing synchronous controller.
    original = world.get_settings()
    if original.synchronous_mode:
        raise RuntimeError("Use a fresh dedicated asynchronous CARLA server")
    settings = world.get_settings()
    settings.synchronous_mode = True
    settings.fixed_delta_seconds = 0.05
    settings.no_rendering_mode = headless
    world.apply_settings(settings)
    actors = []
    try:
        yield actors
    finally:
        for actor in reversed(actors):
            try:
                if hasattr(actor, 'stop'):
                    actor.stop()
                actor.destroy()
            except RuntimeError as exc:
                print(f"Cleanup warning: {exc}", file=sys.stderr)
        world.apply_settings(original)


def direction(carla, yaw, forward, strafe):
    a = math.radians(yaw)
    n = math.hypot(forward, strafe)
    if n == 0:
        return carla.Vector3D(0, 0, 0)
    return carla.Vector3D((math.cos(a)*forward-math.sin(a)*strafe)/n,
                          (math.sin(a)*forward+math.cos(a)*strafe)/n, 0)


def smoke(carla, world, actors):
    """Test actual spawned model identity and locomotion, not just catalogue strings."""
    results = []
    for kind, model in OFFICERS.items():
        actor = spawn_officer(carla, world, kind)
        actors.append(actor)
        for _ in range(20):
            world.tick()
        origin = actor.get_location()
        max_distance = 0.0
        # Try several directions to allow for nearby obstacles, no teleportation.
        for heading in (0, 90, 180, 270):
            actor.apply_control(carla.WalkerControl(direction=direction(carla, heading, 1, 0), speed=1.4, jump=False))
            for _ in range(30):
                world.tick()
                pos = actor.get_location()
                max_distance = max(max_distance, math.hypot(pos.x-origin.x, pos.y-origin.y))
            if max_distance > 0.35:
                break
        actor.apply_control(carla.WalkerControl(direction=direction(carla, 0, 0, 0), speed=0.0, jump=False))
        if max_distance <= 0.35:
            raise RuntimeError(f"{model} spawned but did not physically walk")
        results.append({'blueprint': model, 'actual_type': actor.type_id, 'actor_id': actor.id,
                        'movement_m': round(max_distance, 3)})
    return results


def play(carla, world, actors, kind, size):
    import pygame
    pygame.init()
    screen = pygame.display.set_mode(size)
    pygame.display.set_caption("MetroSim | Native Town12 character preview")
    clock = pygame.time.Clock()
    font = pygame.font.Font(None, 24)
    images = queue.Queue(maxsize=2)

    def receive(img):
        # Keep the latest frames only, do not block the simulator callback.
        try:
            images.put_nowait(img)
        except queue.Full:
            try:
                images.get_nowait()
            except queue.Empty:
                pass
            try:
                images.put_nowait(img)
            except queue.Full:
                pass

    def spawn(kind):
        officer = spawn_officer(carla, world, kind)
        actors.append(officer)
        return officer

    try:
        actor = spawn(kind)
        library = world.get_blueprint_library()
        camera_bp = library.find('sensor.camera.rgb')
        camera_bp.set_attribute('image_size_x', str(size[0]))
        camera_bp.set_attribute('image_size_y', str(size[1]))
        camera_bp.set_attribute('fov', '85')
        # A movable independent camera follows the actual actor, not an invented mesh.
        camera = world.spawn_actor(camera_bp, actor.get_transform())
        actors.append(camera)
        camera.listen(receive)
        yaw = actor.get_transform().rotation.yaw
        pitch = -10.0
        frame = None
        first = True
        frame_deadline = time.monotonic() + 25
        running = True
        pygame.event.set_grab(True)
        pygame.mouse.set_visible(False)
        pygame.mouse.get_rel()
        while running:
            for event in pygame.event.get():
                if event.type == pygame.QUIT or (event.type == pygame.KEYDOWN and event.key == pygame.K_ESCAPE):
                    running = False
                elif event.type == pygame.KEYDOWN and event.key in (pygame.K_1, pygame.K_2):
                    next_kind = 'female' if event.key == pygame.K_1 else 'male'
                    if next_kind != kind:
                        new_actor = spawn(next_kind)
                        actor.destroy()
                        actors.remove(actor)
                        actor, kind = new_actor, next_kind
                        yaw = actor.get_transform().rotation.yaw
                        first = True
                        frame_deadline = time.monotonic() + 25
                        frame = None
                        while not images.empty():
                            try:
                                images.get_nowait()
                            except queue.Empty:
                                break
            if not running:
                break
            mx, my = pygame.mouse.get_rel()
            yaw += mx * 0.15
            pitch = max(-50, min(20, pitch - my * 0.12))
            keys = pygame.key.get_pressed()
            f = int(keys[pygame.K_w]) - int(keys[pygame.K_s])
            s = int(keys[pygame.K_d]) - int(keys[pygame.K_a])
            velocity = 3.0 if keys[pygame.K_LSHIFT] or keys[pygame.K_RSHIFT] else 1.4
            actor.apply_control(carla.WalkerControl(direction=direction(carla, yaw, f, s),
                                                     speed=velocity if f or s else 0.0,
                                                     jump=bool(keys[pygame.K_SPACE])))
            p = actor.get_location()
            a = math.radians(yaw)
            camera.set_transform(carla.Transform(
                carla.Location(x=p.x-4.5*math.cos(a), y=p.y-4.5*math.sin(a), z=p.z+2.0),
                carla.Rotation(pitch=pitch, yaw=yaw)))
            world.tick()
            # Wait for a real RGB frame on startup, then use the most recent
            # completed image; GPU sensors may legitimately be several ticks late.
            for _ in range(2):
                try:
                    frame = images.get(timeout=0.03 if first else 0.005)
                except queue.Empty:
                    break
            if first and frame is not None:
                first = False
            if first and time.monotonic() > frame_deadline:
                raise RuntimeError("No RGB frames from CARLA: use the graphical runtime, not -nullrhi/no-rendering mode")
            screen.fill((13, 18, 23))
            if frame is not None:
                picture = pygame.image.frombuffer(bytes(frame.raw_data), (frame.width, frame.height), 'BGRA')
                screen.blit(picture, (0, 0))
            else:
                screen.blit(font.render("Waiting for real CARLA camera frames...", True, (255, 255, 255)), (20, 70))
            labels = [f"Town12 | {kind.title()} police | {OFFICERS[kind]}",
                      "WASD / mouse  |  Shift run  |  Space jump  |  1/2 officer  |  Esc exit",
                      "Native visual preview — not the integrated minister simulation"]
            for index, label in enumerate(labels):
                surface = font.render(label, True, (255, 255, 255), (15, 22, 30))
                screen.blit(surface, (12, 12 + index*25))
            pygame.display.flip()
            clock.tick(20)
    finally:
        pygame.event.set_grab(False)
        pygame.mouse.set_visible(True)
        pygame.quit()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, default=2000)
    parser.add_argument('--load-town12', action='store_true', help='explicitly replace the map on a dedicated localhost server')
    parser.add_argument('--officer', choices=OFFICERS, default='female')
    parser.add_argument('--smoke', action='store_true', help='headless actual actor creation and locomotion test')
    parser.add_argument('--report', type=Path, help='write machine-readable headless report')
    parser.add_argument('--width', type=int, default=1280)
    parser.add_argument('--height', type=int, default=720)
    args = parser.parse_args()
    record = {'map': MAP, 'status': 'failed', 'actual_runtime': False,
              'minister_simulation_integrated': False, 'gpu_rendering_verified': False}
    try:
        import carla
        client = carla.Client('127.0.0.1', args.port)
        client.set_timeout(120.0)
        record.update(client_version=client.get_client_version(), server_version=client.get_server_version())
        if record['client_version'] != record['server_version']:
            raise RuntimeError("CARLA client/server versions differ; use the wheel shipped with the server")
        world = town12(client, args.load_town12)
        record['actual_runtime'] = True
        record['actual_map'] = world.get_map().name
        ids = blueprint_ids(world)
        record['police_blueprints'] = sorted(set(OFFICERS.values()) & ids)
        with session(world, args.smoke) as actors:
            if args.smoke:
                record['walkers'] = smoke(carla, world, actors)
            else:
                play(carla, world, actors, args.officer, (args.width, args.height))
        record['status'] = 'passed' if args.smoke else 'preview_closed'
        return 0
    except (RuntimeError, ImportError, OSError, ValueError) as exc:
        record['error'] = str(exc)
        print(f"Town12 preview failed: {exc}", file=sys.stderr)
        return 1
    finally:
        if args.report:
            args.report.parent.mkdir(parents=True, exist_ok=True)
            args.report.write_text(json.dumps(record, indent=2)+'\n', encoding='utf-8')
        if args.smoke:
            print(json.dumps(record, indent=2))


if __name__ == '__main__':
    raise SystemExit(main())
