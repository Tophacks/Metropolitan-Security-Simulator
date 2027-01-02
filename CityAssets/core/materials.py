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
    "car_glass": dict(color=(0.012, 0.018, 0.020), rough=0.05, spec=0.9, alpha=0.42),
    "glass_facade": dict(color=(0.05, 0.085, 0.11), metal=0.35, rough=0.10),
    "glass_lit": dict(color=(0.9, 0.62, 0.32), rough=0.3, emit=(1.0, 0.72, 0.40), power=0.9),
    "rubber": dict(color=(0.014, 0.014, 0.015), rough=0.85),
    "alloy": dict(color=(0.52, 0.53, 0.55), metal=1.0, rough=0.32),
    "steel": dict(color=(0.34, 0.35, 0.36), metal=0.9, rough=0.45),
    "steel_dark": dict(color=(0.07, 0.075, 0.08), metal=0.7, rough=0.5),
    "trim": dict(color=(0.02, 0.02, 0.022), rough=0.6),
    "cabin": dict(color=(0.085, 0.088, 0.095), rough=0.75),  # dashboards and linings
    "deck": dict(color=(0.20, 0.22, 0.235), rough=0.9),  # walking decks with a grip surface
    "screen": dict(color=(0.010, 0.022, 0.030), rough=0.16, emit=(0.10, 0.34, 0.46), power=0.35),  # instruments and displays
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
    # Skin tones for hands and arms; faces are painted from the same colours.
    "skin_1": dict(color=(0.560, 0.330, 0.235), rough=0.50, tile="skin", skin=True),
    "skin_2": dict(color=(0.330, 0.170, 0.100), rough=0.48, tile="skin", skin=True),
    "skin_3": dict(color=(0.105, 0.048, 0.029), rough=0.45, tile="skin", skin=True),
    "skin_4": dict(color=(0.640, 0.415, 0.315), rough=0.50, tile="skin", skin=True),
    "skin_5": dict(color=(0.450, 0.250, 0.150), rough=0.49, tile="skin", skin=True),
    "skin_6": dict(color=(0.200, 0.095, 0.055), rough=0.46, tile="skin", skin=True),
    "skin_hand": dict(color=(1, 1, 1), rough=0.50, image="hand", normal="hand_normal", skin=True),
    "skin_face": dict(color=(1, 1, 1), rough=0.54, spec=0.40, image="face", normal="face_normal", skin=True),
    "skin_lips": dict(color=(1, 1, 1), rough=0.34, image="face", normal="face_normal", skin=True),
    "skin_wet": dict(color=(0.46, 0.24, 0.20), rough=0.16, spec=0.6),
    "eyeball": dict(color=(1, 1, 1), rough=0.05, spec=0.6, image="eye"),
    "mouth_inside": dict(color=(0.09, 0.012, 0.012), rough=0.35),
    "tongue": dict(color=(0.36, 0.09, 0.08), rough=0.38),
    "tooth": dict(color=(0.66, 0.60, 0.48), rough=0.22),
    "nail": dict(color=(0.60, 0.38, 0.30), rough=0.28),
    "nail_dark": dict(color=(0.28, 0.15, 0.11), rough=0.30),
    "eyelash": dict(color=(0.008, 0.006, 0.005), rough=0.6, image="strands", cut=True, two_sided=True),
    "hair_dark": dict(color=(0.013, 0.009, 0.007), rough=0.42, image="strands", cut=True, two_sided=True),
    "hair_brown": dict(color=(0.070, 0.034, 0.016), rough=0.42, image="strands", cut=True, two_sided=True),
    "hair_auburn": dict(color=(0.125, 0.036, 0.013), rough=0.42, image="strands", cut=True, two_sided=True),
    "hair_blond": dict(color=(0.300, 0.180, 0.080), rough=0.42, image="strands", cut=True, two_sided=True),
    "hair_grey": dict(color=(0.300, 0.290, 0.275), rough=0.45, image="strands", cut=True, two_sided=True),
    # Fabric, leather, webbing and hard kit. `tile` names a woven or grained surface, `sheen` is the soft edge light of fibres.
    "cloth_navy": dict(color=(0.013, 0.020, 0.048), rough=0.88, tile="twill", sheen=0.25),
    "cloth_midnight": dict(color=(0.007, 0.009, 0.020), rough=0.86, tile="serge", sheen=0.22),
    "cloth_black": dict(color=(0.012, 0.012, 0.014), rough=0.88, tile="twill", sheen=0.20),
    "cloth_blue": dict(color=(0.055, 0.130, 0.290), rough=0.85, tile="poplin", sheen=0.25),
    "cloth_pale_blue": dict(color=(0.330, 0.440, 0.580), rough=0.84, tile="poplin", sheen=0.20),
    "cloth_grey": dict(color=(0.135, 0.140, 0.150), rough=0.87, tile="serge", sheen=0.25),
    "cloth_charcoal": dict(color=(0.036, 0.038, 0.043), rough=0.87, tile="serge", sheen=0.25),
    "cloth_tan": dict(color=(0.360, 0.250, 0.135), rough=0.88, tile="twill", sheen=0.25),
    "cloth_white": dict(color=(0.690, 0.690, 0.670), rough=0.84, tile="poplin", sheen=0.15),
    "cloth_wine": dict(color=(0.170, 0.018, 0.034), rough=0.87, tile="serge", sheen=0.28),
    "cloth_green": dict(color=(0.028, 0.105, 0.062), rough=0.88, tile="twill", sheen=0.25),
    "cloth_teal": dict(color=(0.010, 0.080, 0.092), rough=0.87, tile="twill", sheen=0.25),
    "cloth_olive": dict(color=(0.080, 0.090, 0.046), rough=0.90, tile="twill", sheen=0.22),
    "cloth_turnout": dict(color=(0.400, 0.265, 0.100), rough=0.93, tile="ripstop", sheen=0.15),
    "cloth_orange": dict(color=(0.780, 0.150, 0.012), rough=0.85, tile="ripstop", sheen=0.15),
    "knit_black": dict(color=(0.013, 0.013, 0.015), rough=0.92, tile="knit", sheen=0.35),
    "knit_navy": dict(color=(0.012, 0.018, 0.042), rough=0.92, tile="knit", sheen=0.35),
    "body_suit": dict(color=(0.200, 0.215, 0.235), rough=0.80, tile="knit", sheen=0.20),
    "denim": dict(color=(0.042, 0.070, 0.130), rough=0.90, tile="denim", sheen=0.18),
    "leather": dict(color=(0.016, 0.012, 0.010), rough=0.42, tile="leather"),
    "leather_polished": dict(color=(0.008, 0.008, 0.009), rough=0.16, tile="leather", coat=0.5),
    "leather_brown": dict(color=(0.095, 0.042, 0.020), rough=0.45, tile="leather"),
    "webbing": dict(color=(0.014, 0.014, 0.015), rough=0.82, tile="webbing"),
    "webbing_olive": dict(color=(0.065, 0.072, 0.036), rough=0.84, tile="webbing"),
    "polymer_navy": dict(color=(0.010, 0.017, 0.045), rough=0.46, tile="moulded"),
    "polymer": dict(color=(0.020, 0.020, 0.022), rough=0.48, tile="moulded"),
    "visor": dict(color=(0.020, 0.026, 0.030), rough=0.05, spec=0.8, coat=0.6),
    "brass": dict(color=(0.640, 0.420, 0.130), metal=1.0, rough=0.26),
    "nickel": dict(color=(0.600, 0.590, 0.570), metal=1.0, rough=0.24),
    "gold_braid": dict(color=(0.560, 0.360, 0.090), metal=0.75, rough=0.42, tile="webbing"),
    "silver_braid": dict(color=(0.560, 0.560, 0.560), metal=0.75, rough=0.42, tile="webbing"),
    "button": dict(color=(0.035, 0.035, 0.040), rough=0.30),
    "patch": dict(color=(1, 1, 1), rough=0.85, image="insignia"),
    "lettering": dict(color=(1, 1, 1), rough=0.60, image="insignia"),
    "hi_vis_yellow": dict(color=(0.60, 0.76, 0.02), rough=0.75, tile="knit", sheen=0.1),
    "hi_vis_orange": dict(color=(0.88, 0.19, 0.01), rough=0.75, tile="knit", sheen=0.1),
    "cloth_slate": dict(color=(0.038, 0.044, 0.052), rough=0.92),
    "polymer_black": dict(color=(0.022, 0.023, 0.026), rough=0.58),
    "polymer_grey": dict(color=(0.12, 0.125, 0.135), rough=0.55),
    "polymer_olive": dict(color=(0.075, 0.082, 0.045), rough=0.6),
    "alloy_dark": dict(color=(0.16, 0.165, 0.175), metal=0.85, rough=0.38),
    "visor_clear": dict(color=(0.30, 0.38, 0.42), rough=0.08, spec=0.8, alpha=0.32),
    "reflective": dict(color=(0.70, 0.72, 0.74), metal=0.2, rough=0.35),
}

#: role -> finish used when neither the generator nor the specification says otherwise
# Hair close to the scalp is solid; only the loose strands over it are cut out.
FINISHES.update({f"{n}_base": {k: v for k, v in f.items() if k not in ("image", "cut", "two_sided")} | {"tile": "strand_lines"} for n, f in list(FINISHES.items()) if n.startswith("hair_")})

DEFAULTS = {
    "paint": "silver", "stripe": None, "roof_paint": None, "door_paint": None, "glass": "glass", "trim": "trim", "tyre": "rubber", "rim": "alloy", "head": "headlamp",
    "tail": "taillamp", "beacon_a": "beacon_blue", "beacon_b": "beacon_red", "amber": "beacon_amber", "screen": "screen", "deck": "deck", "cabin": "cabin", "go": "go", "metal": "steel", "metal_dark": "steel_dark", "badge": "white",
    "wall": "concrete", "wall_accent": "concrete_dark", "window": "glass_facade", "window_lit": "glass_lit", "roof": "concrete_dark", "frame": "steel_dark", "door": "steel_dark",
    "ground": "paving", "road": "asphalt", "marking": "road_paint", "concrete": "concrete", "timber": "timber", "sign": "white",
    "skin": "skin_1", "skin_ear": "skin_1", "hair": "hair_dark", "scalp": "hair_dark", "top": "cloth_blue", "legs": "denim", "shoes": "leather", "hat": "cloth_navy", "vest": "webbing", "vest_band": "reflective", "belt": "leather",
    "shirt": "cloth_white", "glove": "leather", "sole": "rubber", "hat_band": "cloth_black", "peak": "leather_polished", "tie": "cloth_wine", "lanyard": "metro_blue", "bag": "orange",
    "face": "skin_face", "hand": "skin_hand", "face_lips": "skin_lips", "face_wet": "skin_wet", "eye": "eyeball", "mouth_dark": "mouth_inside", "tongue": "tongue", "teeth": "tooth", "lash": "eyelash", "nail": "nail",
    "button": "button", "buckle": "nickel", "polymer": "polymer", "patch": "patch", "lettering": "lettering", "rank": "silver_braid", "piping": "cloth_white", "laces": "webbing", "strap": "webbing", "gaiter": "knit_navy", "lens": "visor", "tank": "works_yellow", "cord": "gold_braid",
}
#: roles that fall back to another role instead of a finish
INHERITS = {"stripe": "paint", "roof_paint": "paint", "door_paint": "paint", "skin_ear": "skin", "scalp": "hair", "collar": "top", "cuff": "top", "placket": "top", "pouch": "belt", "hair_cloth": "hair", "trouser_stripe": "legs", "yoke": "top", "epaulette": "top", "pocket": "top", "sweater": "top"}


def finish_for(role, livery):
    if role in livery:
        return livery[role]
    if role in INHERITS:
        return finish_for(INHERITS[role], livery)
    if role in FINISHES:
        return role
    return DEFAULTS[role]
