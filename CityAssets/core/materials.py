# SPDX-License-Identifier: Apache-2.0
"""Finishes and liveries. Faces carry roles; a livery maps roles to finishes, so one mesh serves many operators.

Every livery, badge and colour scheme here is original and belongs to a fictional organisation.
"""

#: base colour (linear RGB), metallic, roughness, and optional extras
FINISHES = {
    "white": dict(color=(0.78, 0.79, 0.80), rough=0.32, coat=0.5),
    "go": dict(color=(0.01, 0.45, 0.12), rough=0.2, emit=(0.02, 1.0, 0.25), power=1.0),
    "silver": dict(color=(0.42, 0.44, 0.46), metal=0.6, rough=0.3, coat=0.5),
    "graphite": dict(color=(0.045, 0.05, 0.058), metal=0.3, rough=0.32, coat=0.5),
    "black": dict(color=(0.012, 0.012, 0.014), rough=0.35, coat=0.4),
    "navy": dict(color=(0.012, 0.03, 0.095), rough=0.3, coat=0.5),
    "metro_blue": dict(color=(0.02, 0.13, 0.42), rough=0.32, coat=0.5),
    "deep_red": dict(color=(0.42, 0.015, 0.012), rough=0.3, coat=0.5),
    "wine": dict(color=(0.16, 0.012, 0.025), metal=0.2, rough=0.3, coat=0.5),
    "teal": dict(color=(0.012, 0.22, 0.24), rough=0.34, coat=0.4),
    "tan": dict(color=(0.48, 0.33, 0.17), rough=0.4, coat=0.3),
    "ochre": dict(color=(0.55, 0.24, 0.03), rough=0.4, coat=0.3),
    "olive": dict(color=(0.085, 0.10, 0.045), rough=0.55),
    "orange": dict(color=(0.80, 0.16, 0.01), rough=0.42, coat=0.2),
    "works_yellow": dict(color=(0.80, 0.42, 0.01), rough=0.42, coat=0.2),
    "lime": dict(color=(0.48, 0.72, 0.03), rough=0.45),
    "sky": dict(color=(0.22, 0.46, 0.66), rough=0.35, coat=0.4),
    "glass": dict(color=(0.018, 0.026, 0.032), metal=0.0, rough=0.06, spec=0.9),
    "glass_facade": dict(color=(0.05, 0.085, 0.11), metal=0.35, rough=0.10),
    "glass_lit": dict(color=(0.9, 0.62, 0.32), rough=0.3, emit=(1.0, 0.72, 0.40), power=0.9),
    "rubber": dict(color=(0.014, 0.014, 0.015), rough=0.85),
    "alloy": dict(color=(0.52, 0.53, 0.55), metal=1.0, rough=0.32),
    "steel": dict(color=(0.34, 0.35, 0.36), metal=0.9, rough=0.45),
    "steel_dark": dict(color=(0.07, 0.075, 0.08), metal=0.7, rough=0.5),
    "trim": dict(color=(0.02, 0.02, 0.022), rough=0.6),
    "headlamp": dict(color=(0.85, 0.88, 0.9), rough=0.12, emit=(1, 0.97, 0.9), power=0.6),
    "taillamp": dict(color=(0.45, 0.008, 0.008), rough=0.2, emit=(1, 0.03, 0.02), power=0.35),
    "beacon_blue": dict(color=(0.01, 0.06, 0.75), rough=0.15, emit=(0.02, 0.15, 1.0), power=2.0),
    "beacon_red": dict(color=(0.75, 0.01, 0.01), rough=0.15, emit=(1.0, 0.03, 0.02), power=2.0),
    "beacon_amber": dict(color=(0.85, 0.32, 0.01), rough=0.15, emit=(1.0, 0.42, 0.03), power=2.0),
    "brick": dict(color=(0.27, 0.10, 0.065), rough=0.9),
    "brick_pale": dict(color=(0.46, 0.36, 0.25), rough=0.9),
    "concrete": dict(color=(0.40, 0.39, 0.37), rough=0.88),
    "concrete_dark": dict(color=(0.19, 0.19, 0.19), rough=0.9),
    "limestone": dict(color=(0.56, 0.51, 0.42), rough=0.82),
    "render_white": dict(color=(0.68, 0.67, 0.63), rough=0.85),
    "panel_blue": dict(color=(0.06, 0.13, 0.23), metal=0.3, rough=0.45),
    "panel_grey": dict(color=(0.28, 0.30, 0.32), metal=0.4, rough=0.45),
    "copper_green": dict(color=(0.12, 0.30, 0.24), metal=0.3, rough=0.6),
    "asphalt": dict(color=(0.045, 0.046, 0.05), rough=0.93),
    "paving": dict(color=(0.33, 0.32, 0.30), rough=0.9),
    "road_paint": dict(color=(0.72, 0.72, 0.70), rough=0.7),
    "timber": dict(color=(0.32, 0.19, 0.09), rough=0.8),
    "roof_tile": dict(color=(0.11, 0.075, 0.07), rough=0.85),
    "skin_1": dict(color=(0.60, 0.36, 0.25), rough=0.55),
    "skin_2": dict(color=(0.34, 0.18, 0.105), rough=0.55),
    "skin_3": dict(color=(0.11, 0.052, 0.032), rough=0.5),
    "lips": dict(color=(0.30, 0.10, 0.08), rough=0.5),
    "hair_dark": dict(color=(0.014, 0.010, 0.008), rough=0.6),
    "hair_brown": dict(color=(0.085, 0.042, 0.02), rough=0.6),
    "hair_grey": dict(color=(0.30, 0.29, 0.28), rough=0.65),
    "cloth_navy": dict(color=(0.014, 0.022, 0.055), rough=0.9),
    "cloth_black": dict(color=(0.014, 0.014, 0.016), rough=0.9),
    "cloth_blue": dict(color=(0.055, 0.14, 0.32), rough=0.9),
    "cloth_grey": dict(color=(0.16, 0.165, 0.175), rough=0.9),
    "cloth_tan": dict(color=(0.36, 0.25, 0.13), rough=0.92),
    "cloth_white": dict(color=(0.66, 0.66, 0.64), rough=0.88),
    "cloth_wine": dict(color=(0.19, 0.02, 0.04), rough=0.9),
    "cloth_green": dict(color=(0.03, 0.12, 0.07), rough=0.9),
    "cloth_olive": dict(color=(0.09, 0.10, 0.05), rough=0.92),
    "cloth_slate": dict(color=(0.038, 0.044, 0.052), rough=0.92),
    "cloth_turnout": dict(color=(0.42, 0.28, 0.10), rough=0.95),
    "denim": dict(color=(0.045, 0.075, 0.14), rough=0.92),
    "leather": dict(color=(0.03, 0.02, 0.015), rough=0.55),
    "hi_vis_yellow": dict(color=(0.62, 0.80, 0.02), rough=0.7),
    "hi_vis_orange": dict(color=(0.90, 0.20, 0.01), rough=0.7),
    "polymer_black": dict(color=(0.022, 0.023, 0.026), rough=0.58),
    "polymer_grey": dict(color=(0.12, 0.125, 0.135), rough=0.55),
    "polymer_olive": dict(color=(0.075, 0.082, 0.045), rough=0.6),
    "alloy_dark": dict(color=(0.16, 0.165, 0.175), metal=0.85, rough=0.38),
    "visor": dict(color=(0.30, 0.38, 0.42), rough=0.08, spec=0.8, alpha=0.32),
    "reflective": dict(color=(0.70, 0.72, 0.74), metal=0.2, rough=0.35),
}

#: role -> finish used when neither the generator nor the specification says otherwise
DEFAULTS = {
    "paint": "silver", "stripe": None, "roof_paint": None, "door_paint": None, "glass": "glass", "trim": "trim", "tyre": "rubber", "rim": "alloy", "head": "headlamp",
    "tail": "taillamp", "beacon_a": "beacon_blue", "beacon_b": "beacon_red", "amber": "beacon_amber", "go": "go", "metal": "steel", "metal_dark": "steel_dark", "badge": "white",
    "wall": "concrete", "wall_accent": "concrete_dark", "window": "glass_facade", "window_lit": "glass_lit", "roof": "concrete_dark", "frame": "steel_dark", "door": "steel_dark",
    "ground": "paving", "road": "asphalt", "marking": "road_paint", "concrete": "concrete", "timber": "timber", "sign": "white",
    "skin": "skin_1", "hair": "hair_dark", "top": "cloth_blue", "legs": "denim", "shoes": "leather", "hat": "cloth_navy", "vest": "cloth_black", "vest_band": "reflective", "belt": "leather",
    "shirt": "cloth_white", "glove": "leather", "sole": "rubber", "hat_band": "cloth_black", "peak": "black", "tie": "cloth_wine", "lanyard": "metro_blue", "bag": "orange", "eye": "hair_dark", "eye_white": "white", "lips": "lips",
}
#: roles that fall back to another role instead of a finish
INHERITS = {"stripe": "paint", "roof_paint": "paint", "door_paint": "paint"}


def finish_for(role, livery):
    if role in livery:
        return livery[role]
    if role in INHERITS:
        return finish_for(INHERITS[role], livery)
    if role in FINISHES:
        return role
    return DEFAULTS[role]
