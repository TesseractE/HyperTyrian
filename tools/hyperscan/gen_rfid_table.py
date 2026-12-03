#!/usr/bin/env python3
"""
Generate HyperTyrian's X-Men RFID Card Unlock Table (C header + RFID_CARDS.TXT).

Guarantees:
  - Every single one of the 119 Mattel HyperScan X-Men RFID cards (Game ID 3,
    Card IDs 1..119 matching MAME hash/hyperscan_card.xml & physical Topaz tags)
    is mapped.
  - Official Mattel Black Series rarities (Starter 001-006, 1-dot Common,
    2-dot Rare, 3-dot Ultra Rare, Promo P01) correlate directly to Tyrian 2000
    item tier/power/cost.
  - 100% of all 105 locked Tyrian 2000 shop items are unlockable using ONLY
    the 58 physically released Black Series + Promo X-Men cards!
  - All 61 Unreleased Red Series / alternate cards (also present in MAME/Flick)
    provide matching alternate unlocks + Cash / Armor Restore bonuses.
  - Selected cards also grant Add Cash or Restore Armor, usable 3x per session.
"""

import pathlib

# Item categories matching hs_rfid_xmen.h
CAT_NONE = 0
CAT_SHIP = 1
CAT_WEAPON = 2
CAT_SHIELD = 3
CAT_GEN = 4
CAT_SIDEKICK = 5

CAT_NAMES = {
    CAT_SHIP: "Ship",
    CAT_WEAPON: "Weapon",
    CAT_SHIELD: "Shield",
    CAT_GEN: "Generator",
    CAT_SIDEKICK: "Sidekick",
}

# All real Tyrian 2000 items (id -> (name, cost))
SHIPS = {
    1: ("USP Talon", 1000),            # BASIC STARTER
    2: ("SuperCarrot", 60000),
    3: ("Gencore Phoenix", 2000),
    4: ("Gencore Maelstrom", 12000),
    5: ("MicroCorp Stalker", 20000),
    6: ("MicroCorp Stalker-B", 25000),
    7: ("Prototype Stalker-C", 50000),
    8: ("Stalker", 10000),
    9: ("USP Fang", 8000),
    10: ("U-Ship", 8000),
    11: ("Silver Ship", 8000),
    12: ("Nort Ship", 65000),
    13: ("The Stalker 21.126", 65535),
    14: ("Storm", 5000),
    15: ("Red Dragon", 500),
    16: ("Gencore II", 17000),
    17: ("PeteZoomer", 500),
    18: ("Rum Bottle", 500),
}

GENS = {
    1: ("Standard MR-9", 500),         # BASIC STARTER
    2: ("Advanced MR-12", 2000),
    3: ("Gencore Custom MR-12", 5000),
    4: ("Standard MicroFusion", 10000),
    5: ("Advanced MicroFusion", 15000),
    6: ("Gravitron Pulse-Wave", 50000),
}

SHIELDS = {
    1: ("Structural Integrity Field", 100),  # BASIC STARTER
    2: ("Advanced Integrity Field", 250),    # BASIC STARTER
    3: ("Gencore Low Energy Shield", 500),
    4: ("Gencore High Energy Shield", 1000),
    5: ("MicroCorp LXS Class A", 2000),
    6: ("MicroCorp LXS Class B", 4000),
    7: ("MicroCorp LXS Class C", 5000),
    8: ("Gencore Solar Shield", 10000),
    9: ("MicroCorp HXS Class A", 12000),
    10: ("MicroCorp HXS Class B", 20000),
    11: ("MicroCorp HXS Class C", 25000),
}

WEAPONS = {
    1: ("Pulse-Cannon", 500),          # BASIC STARTER
    2: ("Multi-Cannon", 750),
    3: ("Mega Cannon", 1000),
    4: ("Laser", 900),
    5: ("Zica Laser", 1100),
    6: ("Protron Z", 900),
    7: ("Vulcan Cannon", 600),         # BASIC STARTER
    8: ("Lightning Cannon", 1000),
    9: ("Starburst", 900),
    10: ("Multi-Cannon (Rear)", 750),  # BASIC STARTER
    11: ("Sonic Wave", 950),
    12: ("Protron (Rear)", 650),
    13: ("Protron", 600),
    14: ("Wild Ball", 800),
    15: ("Vulcan Cannon (Rear)", 500),
    17: ("Missile Launcher", 850),
    18: ("Fireball", 1000),
    19: ("Mega Pulse", 900),
    20: ("Heavy Missile Launcher", 1000),
    21: ("Rear Heavy Missile Launcher", 1000),
    22: ("Rear Mega Pulse", 900),
    23: ("Banana Blast", 950),
    24: ("Banana Blast Rear", 1100),
    25: ("HotDog Front", 1100),
    26: ("HotDog Rear", 1100),
    27: ("Hyper Pulse", 1050),
    28: ("Guided Micro Bombs", 1100),
    29: ("Heavy Guided Bombs", 1000),
    30: ("Scatter Wave", 900),
    31: ("Guided Bombs", 800),
    32: ("Shuruiken Field", 850),
    33: ("Poison Bomb", 800),
    34: ("Protron Wave", 750),
    35: ("The Orange Juicer", 900),
    36: ("NortShip Super Pulse", 1100),
    37: ("NortShip Spreader", 1100),
    38: ("NortShip Spreader B", 1100),
    39: ("Atomic RailGun", 1101),
    40: ("Widget Beam", 950),
    41: ("Sonic Impulse", 1000),
    42: ("RetroBall", 1000),
    43: ("Needle Laser", 600),
    44: ("Pretzel Missile", 50),
    45: ("Dragon Frost", 700),
    46: ("People Pretzels", 50),
    47: ("Dragon Flame", 50),
}

SIDEKICKS = {
    1: ("Single Shot Option", 3000),
    2: ("Dual Shot Option", 6000),
    3: ("Charge Cannon", 15000),
    4: ("Vulcan Shot Option", 10000),
    5: ("Wobbley", 25000),
    6: ("MegaMissile", 4000),
    7: ("Atom Bombs", 8000),
    8: ("Phoenix Device", 8000),
    9: ("Plasma Storm", 9500),
    10: ("Mini-Missile", 1000),        # BASIC STARTER
    11: ("Buster Rocket", 12500),
    12: ("Zica SuperCharger", 50000),
    13: ("MicroBomb", 4000),
    14: ("8-Way MicroBomb", 7500),
    15: ("Post-It Mine", 7000),
    16: ("Mint-O-Ship", 5000),
    17: ("Zica Flamethrower", 20000),
    18: ("Side Ship", 3000),
    19: ("Companion Ship Warfly", 5000),
    20: ("MicroSol FrontBlaster", 8000),
    21: ("Companion Ship Gerund", 10000),
    22: ("BattleShip-Class Firebomb", 65000),
    23: ("Protron Cannon Indigo", 12000),
    24: ("Companion Ship Quicksilver", 65000),
    25: ("Protron Cannon Tangerine", 30000),
    26: ("MicroSol FrontBlaster II", 14000),
    27: ("Beno Wallop Beam", 20000),
    28: ("Beno Protron System -B-", 30000),
    29: ("Tropical Cherry Companion", 8000),
    30: ("Satellite Marlo", 2000),
    31: ("Bubble Gum-Gun", 6000),
    32: ("Flying Punch", 5000),
}

STARTERS = {
    (CAT_SHIP, 1),
    (CAT_GEN, 1),
    (CAT_SHIELD, 1),
    (CAT_SHIELD, 2),
    (CAT_WEAPON, 1),
    (CAT_WEAPON, 7),
    (CAT_WEAPON, 10),
    (CAT_SIDEKICK, 10),
}

def item_name(cat, iid):
    if cat == CAT_SHIP: return SHIPS[iid][0]
    if cat == CAT_GEN: return GENS[iid][0]
    if cat == CAT_SHIELD: return SHIELDS[iid][0]
    if cat == CAT_WEAPON: return WEAPONS[iid][0]
    if cat == CAT_SIDEKICK: return SIDEKICKS[iid][0]
    return ""

# Format of each entry:
# rfid_id: (printed_no, rarity_str, card_name, card_type, [(cat, id), ...], cash_bonus, armor_restore)
# Official Black Series (001-057 + P01) rarities from Mattel X-Men checklist:
#   "Starter (1-Dot)" -> Pack-in cards 001-006
#   "Common (1-Dot)"  -> 1-dot Black Series cards
#   "Rare (2-Dot)"    -> 2-dot Black Series cards (Characters & Ultimates)
#   "Ultra (3-Dot)"   -> 3-dot Black Series cards (Finishing Moves & Elite Mods)
#   "Promo (Ultra)"   -> P01 Ultimate Lady Deathstrike
#   "Red (Unreleased)"-> Unreleased Red Series / alternate Ultimates (MAME/Flick)

CARDS = {
    # === STARTER PACK-IN CARDS (Black Series 001-006, 1-Dot) ===
    1:   ("001", "Starter (1-Dot)", "Wolverine", "Character",
          [(CAT_SHIP, 3), (CAT_WEAPON, 2)], 0, 0),
    31:  ("002", "Starter (1-Dot)", "Lady Deathstrike", "Character",
          [(CAT_WEAPON, 4), (CAT_SIDEKICK, 1)], 0, 0),
    42:  ("003", "Starter (1-Dot)", "Adamantium Claws", "Attack MOD",
          [(CAT_WEAPON, 13), (CAT_WEAPON, 15)], 0, 0),
    54:  ("004", "Starter (1-Dot)", "Big Chill", "Attack MOD",
          [(CAT_WEAPON, 17), (CAT_SIDEKICK, 30)], 0, 0),
    72:  ("005", "Starter (1-Dot)", "Cyborg Assault", "Attack MOD",
          [(CAT_GEN, 2), (CAT_SHIELD, 3)], 0, 0),
    116: ("006", "Starter (1-Dot)", "Strength Room", "Danger Room",
          [(CAT_WEAPON, 12), (CAT_SIDEKICK, 18)], 2500, 0),

    # === BLACK SERIES 1-DOT COMMON CARDS ===
    37:  ("016", "Common (1-Dot)", "Blob", "Character",
          [(CAT_SHIP, 10), (CAT_SIDEKICK, 16)], 0, 0),
    43:  ("027", "Common (1-Dot)", "Accelerated Healing", "Defense MOD",
          [(CAT_SHIELD, 5), (CAT_SIDEKICK, 13)], 0, 1),
    44:  ("028", "Common (1-Dot)", "Thunder n' Lightning", "Attack MOD",
          [(CAT_WEAPON, 9), (CAT_SIDEKICK, 6)], 0, 0),
    45:  ("029", "Common (1-Dot)", "Hover Hold", "Defense MOD",
          [(CAT_SHIP, 14), (CAT_SIDEKICK, 19)], 0, 0),
    46:  ("030", "Common (1-Dot)", "Vapor-eyes", "Attack MOD",
          [(CAT_WEAPON, 43), (CAT_WEAPON, 6)], 0, 0),
    47:  ("031", "Common (1-Dot)", "Cool Head", "Defense MOD",
          [(CAT_GEN, 3), (CAT_SIDEKICK, 2)], 0, 0),
    55:  ("032", "Common (1-Dot)", "Below Zero", "Defense MOD",
          [(CAT_SHIELD, 6), (CAT_SIDEKICK, 15)], 0, 0),
    58:  ("033", "Common (1-Dot)", "Telepathic Touch", "Attack MOD",
          [(CAT_WEAPON, 11), (CAT_WEAPON, 34)], 0, 0),
    59:  ("034", "Common (1-Dot)", "Psychic Shield", "Defense MOD",
          [(CAT_SHIP, 11), (CAT_SIDEKICK, 31)], 0, 0),
    62:  ("035", "Common (1-Dot)", "Metallic Mayhem", "Attack MOD",
          [(CAT_WEAPON, 3), (CAT_WEAPON, 32)], 0, 0),
    63:  ("036", "Common (1-Dot)", "Magnetic Maneuver", "Defense MOD",
          [(CAT_SHIP, 9), (CAT_SIDEKICK, 14)], 0, 0),
    73:  ("037", "Common (1-Dot)", "Adamantium Skeleton", "Defense MOD",
          [(CAT_SHIELD, 7), (CAT_SIDEKICK, 32)], 0, 1),
    68:  ("038", "Common (1-Dot)", "Morph Queen", "Attack MOD",
          [(CAT_WEAPON, 14), (CAT_WEAPON, 30)], 0, 0),
    69:  ("039", "Common (1-Dot)", "Shapely Shifting", "Defense MOD",
          [(CAT_SHIP, 8), (CAT_SIDEKICK, 29)], 0, 0),
    76:  ("040", "Common (1-Dot)", "Toxic Tentacles", "Attack MOD",
          [(CAT_WEAPON, 33), (CAT_WEAPON, 31)], 0, 0),
    77:  ("041", "Common (1-Dot)", "Red Guard", "Defense MOD",
          [(CAT_SHIP, 4), (CAT_SIDEKICK, 8)], 0, 0),
    78:  ("042", "Common (1-Dot)", "Unstoppable Force", "Attack MOD",
          [(CAT_WEAPON, 18), (CAT_SIDEKICK, 7)], 0, 0),
    79:  ("043", "Common (1-Dot)", "Superhuman Resistant", "Defense MOD",
          [(CAT_SHIELD, 4), (CAT_SIDEKICK, 9)], 0, 1),
    102: ("044", "Common (1-Dot)", "Projectile Shield", "Defense MOD",
          [(CAT_GEN, 4), (CAT_SIDEKICK, 20)], 0, 0),
    107: ("047", "Common (1-Dot)", "Melee Shield", "Defense MOD",
          [(CAT_WEAPON, 44), (CAT_WEAPON, 46)], 0, 0),
    110: ("049", "Common (1-Dot)", "Half as Nice", "Attack MOD",
          [(CAT_WEAPON, 35), (CAT_SHIP, 18)], 3500, 0),
    41:  ("052", "Common (1-Dot)", "Professor X", "Character",
          [(CAT_SHIELD, 8)], 5000, 0),
    114: ("053", "Common (1-Dot)", "Durability Room", "Danger Room",
          [(CAT_SHIELD, 5)], 2500, 1),
    115: ("054", "Common (1-Dot)", "Speed Room", "Danger Room",
          [(CAT_SHIP, 14)], 2500, 0),
    117: ("055", "Common (1-Dot)", "Intelligence Room", "Danger Room",
          [(CAT_GEN, 3)], 2500, 0),
    118: ("056", "Common (1-Dot)", "Fighting Skills Room", "Danger Room",
          [(CAT_WEAPON, 32)], 2500, 0),
    119: ("057", "Common (1-Dot)", "Energy Projection Room", "Danger Room",
          [(CAT_WEAPON, 6)], 2500, 0),

    # === BLACK SERIES 2-DOT RARE CARDS (Characters & Ultimates) ===
    2:   ("007", "Rare (2-Dot)", "Ultimate Wolverine", "Ultimate Character",
          [(CAT_SHIP, 6), (CAT_SIDEKICK, 3)], 10000, 0),
    3:   ("008", "Rare (2-Dot)", "Storm", "Character",
          [(CAT_WEAPON, 8), (CAT_SIDEKICK, 4)], 0, 0),
    5:   ("009", "Rare (2-Dot)", "Cyclops", "Character",
          [(CAT_WEAPON, 5), (CAT_SIDEKICK, 21)], 0, 0),
    13:  ("010", "Rare (2-Dot)", "Iceman", "Character",
          [(CAT_WEAPON, 45), (CAT_SIDEKICK, 23)], 0, 0),
    17:  ("011", "Rare (2-Dot)", "Jean Grey/Phoenix", "Character",
          [(CAT_SHIP, 16), (CAT_WEAPON, 19)], 0, 0),
    21:  ("012", "Rare (2-Dot)", "Magneto", "Character",
          [(CAT_SHIP, 5), (CAT_SHIELD, 9)], 0, 0),
    18:  ("013", "Rare (2-Dot)", "Ultimate Jean Grey/Phoenix", "Ultimate Character",
          [(CAT_GEN, 5), (CAT_SHIELD, 10), (CAT_SIDEKICK, 25)], 10000, 0),
    27:  ("014", "Rare (2-Dot)", "Mystique", "Character",
          [(CAT_SHIP, 17), (CAT_WEAPON, 22)], 0, 0),
    35:  ("015", "Rare (2-Dot)", "Omega Red", "Character",
          [(CAT_SHIP, 15), (CAT_SIDEKICK, 17)], 0, 0),

    # === BLACK SERIES 3-DOT ULTRA RARE CARDS (Finishing Moves & Elite Mods) ===
    82:  ("017", "Ultra (3-Dot)", "Adamantium Mayhem", "Finishing Move",
          [(CAT_SHIP, 7), (CAT_WEAPON, 39)], 0, 0),
    83:  ("018", "Ultra (3-Dot)", "Sun Burst", "Finishing Move",
          [(CAT_WEAPON, 27), (CAT_SIDEKICK, 27), (CAT_WEAPON, 47)], 0, 0),
    84:  ("019", "Ultra (3-Dot)", "Devastating Optic Blast", "Finishing Move",
          [(CAT_WEAPON, 40), (CAT_SIDEKICK, 12)], 0, 0),
    88:  ("020", "Ultra (3-Dot)", "Super Freeze", "Finishing Move",
          [(CAT_WEAPON, 28), (CAT_SIDEKICK, 26)], 0, 0),
    90:  ("021", "Ultra (3-Dot)", "Mental Bolt", "Finishing Move",
          [(CAT_GEN, 6), (CAT_SIDEKICK, 24)], 0, 0),
    92:  ("022", "Ultra (3-Dot)", "Shrapnel", "Finishing Move",
          [(CAT_SHIP, 12), (CAT_WEAPON, 36)], 0, 0),
    97:  ("023", "Ultra (3-Dot)", "Spinning Death", "Finishing Move",
          [(CAT_WEAPON, 37), (CAT_WEAPON, 38)], 0, 0),
    95:  ("024", "Ultra (3-Dot)", "Rapid Fire Destruction", "Finishing Move",
          [(CAT_WEAPON, 20), (CAT_WEAPON, 21)], 0, 0),
    99:  ("025", "Ultra (3-Dot)", "Lethal Injection", "Finishing Move",
          [(CAT_WEAPON, 29), (CAT_SIDEKICK, 22)], 0, 0),
    100: ("026", "Ultra (3-Dot)", "Gravity Press", "Finishing Move",
          [(CAT_SHIP, 13), (CAT_SIDEKICK, 28)], 0, 0),
    103: ("045", "Ultra (3-Dot)", "Auto Duck", "Defense MOD",
          [(CAT_SHIP, 2), (CAT_WEAPON, 23)], 0, 0),
    106: ("046", "Ultra (3-Dot)", "Resurrect!", "Defense MOD",
          [(CAT_SHIELD, 11), (CAT_WEAPON, 24)], 5000, 1),
    108: ("048", "Ultra (3-Dot)", "Triple Strike", "Attack MOD",
          [(CAT_WEAPON, 25), (CAT_WEAPON, 26)], 15000, 0),
    112: ("050", "Ultra (3-Dot)", "Projectile Vengeance", "Attack MOD",
          [(CAT_WEAPON, 41), (CAT_SIDEKICK, 5)], 0, 0),
    113: ("051", "Ultra (3-Dot)", "Melee Vengeance", "Attack MOD",
          [(CAT_WEAPON, 42), (CAT_SIDEKICK, 11)], 0, 0),

    # === BLACK SERIES PROMO CARD (Special Bonus: +20,000 CR + Full Armor/Shield Restore!) ===
    32:  ("P01", "Promo (Ultra)", "Ultimate Lady Deathstrike", "Ultimate Promo",
          [(CAT_SHIP, 18), (CAT_WEAPON, 47), (CAT_SIDEKICK, 25)], 20000, 1),

    # === UNRELEASED RED SERIES & ALTERNATE ULTIMATE CARDS (MAME / Flick full set) ===
    4:   ("RED", "Red (Unreleased)", "Ultimate Storm", "Ultimate Character",
          [(CAT_SHIP, 14), (CAT_WEAPON, 8)], 10000, 0),
    6:   ("RED", "Red (Unreleased)", "Ultimate Cyclops", "Ultimate Character",
          [(CAT_WEAPON, 5), (CAT_WEAPON, 39)], 10000, 0),
    7:   ("058", "Red (Unreleased)", "Gambit", "Character",
          [(CAT_SHIP, 9), (CAT_WEAPON, 32)], 0, 0),
    8:   ("RED", "Red (Unreleased)", "Ultimate Gambit", "Ultimate Character",
          [(CAT_SHIP, 7), (CAT_SIDEKICK, 11)], 10000, 0),
    9:   ("059", "Red (Unreleased)", "Colossus", "Character",
          [(CAT_SHIELD, 9), (CAT_SHIP, 5)], 0, 0),
    10:  ("RED", "Red (Unreleased)", "Ultimate Colossus", "Ultimate Character",
          [(CAT_SHIELD, 11), (CAT_SHIP, 12)], 10000, 1),
    11:  ("060", "Red (Unreleased)", "Nightcrawler", "Character",
          [(CAT_SHIP, 11), (CAT_WEAPON, 11)], 0, 0),
    12:  ("RED", "Red (Unreleased)", "Ultimate Nightcrawler", "Ultimate Character",
          [(CAT_SHIP, 13), (CAT_WEAPON, 41)], 10000, 0),
    14:  ("RED", "Red (Unreleased)", "Ultimate Iceman", "Ultimate Character",
          [(CAT_WEAPON, 45), (CAT_SHIELD, 10)], 10000, 0),
    15:  ("061", "Red (Unreleased)", "Rogue", "Character",
          [(CAT_GEN, 4), (CAT_SIDEKICK, 21)], 0, 1),
    16:  ("RED", "Red (Unreleased)", "Ultimate Rogue", "Ultimate Character",
          [(CAT_GEN, 6), (CAT_SIDEKICK, 24)], 10000, 1),
    19:  ("062", "Red (Unreleased)", "Beast", "Character",
          [(CAT_GEN, 5), (CAT_SIDEKICK, 20)], 0, 0),
    20:  ("RED", "Red (Unreleased)", "Ultimate Beast", "Ultimate Character",
          [(CAT_SHIP, 16), (CAT_SIDEKICK, 26)], 10000, 0),
    22:  ("RED", "Red (Unreleased)", "Ultimate Magneto", "Ultimate Character",
          [(CAT_SHIP, 12), (CAT_GEN, 6)], 10000, 0),
    23:  ("063", "Red (Unreleased)", "Juggernaut", "Character",
          [(CAT_SHIP, 6), (CAT_WEAPON, 3)], 0, 0),
    24:  ("RED", "Red (Unreleased)", "Ultimate Juggernaut", "Ultimate Character",
          [(CAT_SHIP, 13), (CAT_SIDEKICK, 22)], 10000, 0),
    25:  ("064", "Red (Unreleased)", "Toad", "Character",
          [(CAT_WEAPON, 33), (CAT_SIDEKICK, 31)], 0, 0),
    26:  ("RED", "Red (Unreleased)", "Ultimate Toad", "Ultimate Character",
          [(CAT_SHIP, 2), (CAT_WEAPON, 23)], 10000, 0),
    28:  ("RED", "Red (Unreleased)", "Ultimate Mystique", "Ultimate Character",
          [(CAT_SHIP, 17), (CAT_WEAPON, 37)], 10000, 0),
    29:  ("065", "Red (Unreleased)", "Sabretooth", "Character",
          [(CAT_WEAPON, 19), (CAT_SIDEKICK, 4)], 0, 0),
    30:  ("066", "Red (Unreleased)", "Ultimate Sabretooth", "Ultimate Character",
          [(CAT_SHIP, 7), (CAT_SIDEKICK, 17)], 10000, 0),
    33:  ("067", "Red (Unreleased)", "Scarlet Witch", "Character",
          [(CAT_WEAPON, 34), (CAT_SIDEKICK, 9)], 0, 0),
    34:  ("RED", "Red (Unreleased)", "Ultimate Scarlet Witch", "Ultimate Character",
          [(CAT_WEAPON, 47), (CAT_SIDEKICK, 12)], 10000, 0),
    36:  ("RED", "Red (Unreleased)", "Ultimate Omega Red", "Ultimate Character",
          [(CAT_SHIP, 15), (CAT_WEAPON, 29)], 10000, 0),
    38:  ("RED", "Red (Unreleased)", "Ultimate Blob", "Ultimate Character",
          [(CAT_SHIELD, 11), (CAT_SIDEKICK, 5)], 10000, 0),
    39:  ("068", "Red (Unreleased)", "Sentinel", "Character",
          [(CAT_SHIP, 4), (CAT_WEAPON, 20)], 0, 0),
    40:  ("RED", "Red (Unreleased)", "Ultimate Sentinel", "Ultimate Character",
          [(CAT_SHIP, 12), (CAT_WEAPON, 36)], 10000, 0),
    48:  ("069", "Red (Unreleased)", "Death Dealer", "Attack MOD",
          [(CAT_WEAPON, 30)], 2000, 0),
    49:  ("070", "Red (Unreleased)", "Kinetic Cover", "Defense MOD",
          [(CAT_SHIELD, 6)], 2000, 0),
    50:  ("071", "Red (Unreleased)", "Brutal Force", "Attack MOD",
          [(CAT_WEAPON, 18)], 2000, 0),
    51:  ("072", "Red (Unreleased)", "Steel-like Skin", "Defense MOD",
          [(CAT_SHIELD, 7)], 0, 1),
    52:  ("073", "Red (Unreleased)", "Teleportation", "Attack MOD",
          [(CAT_WEAPON, 27)], 2000, 0),
    53:  ("074", "Red (Unreleased)", "Escape Artist", "Defense MOD",
          [(CAT_SIDEKICK, 19)], 2000, 0),
    56:  ("075", "Red (Unreleased)", "Absorption", "Attack MOD",
          [(CAT_GEN, 4)], 2500, 0),
    57:  ("076", "Red (Unreleased)", "Escape Flight", "Defense MOD",
          [(CAT_SHIP, 10)], 2000, 0),
    60:  ("077", "Red (Unreleased)", "Real McCoy", "Attack MOD",
          [(CAT_SIDEKICK, 20)], 2000, 0),
    61:  ("078", "Red (Unreleased)", "Passive Aggression", "Defense MOD",
          [(CAT_SHIELD, 8)], 2000, 0),
    64:  ("079", "Red (Unreleased)", "Power of Cyttorak", "Attack MOD",
          [(CAT_WEAPON, 21)], 2500, 0),
    65:  ("080", "Red (Unreleased)", "Armored Helmet", "Defense MOD",
          [(CAT_SHIELD, 9)], 0, 1),
    66:  ("081", "Red (Unreleased)", "Amphibian Assault", "Attack MOD",
          [(CAT_WEAPON, 14)], 2000, 0),
    67:  ("082", "Red (Unreleased)", "Goop Swoop", "Defense MOD",
          [(CAT_SIDEKICK, 15)], 2000, 0),
    70:  ("083", "Red (Unreleased)", "Killer Instinct", "Attack MOD",
          [(CAT_WEAPON, 22)], 2500, 0),
    71:  ("084", "Red (Unreleased)", "Rapid Recovery", "Defense MOD",
          [(CAT_SHIELD, 10)], 0, 1),
    74:  ("085", "Red (Unreleased)", "Chaos Magick", "Attack MOD",
          [(CAT_WEAPON, 42)], 2500, 0),
    75:  ("086", "Red (Unreleased)", "Scarlet Leather", "Defense MOD",
          [(CAT_SIDEKICK, 29)], 2000, 0),
    80:  ("087", "Red (Unreleased)", "Mutant Extermination", "Attack MOD",
          [(CAT_WEAPON, 38)], 3000, 0),
    81:  ("088", "Red (Unreleased)", "Adaptive Mode", "Defense MOD",
          [(CAT_GEN, 5)], 2500, 0),
    85:  ("089", "Red (Unreleased)", "52 Card Slice", "Finishing Move",
          [(CAT_WEAPON, 39), (CAT_SIDEKICK, 25)], 5000, 0),
    86:  ("090", "Red (Unreleased)", "Power Driver", "Finishing Move",
          [(CAT_SHIP, 6), (CAT_SIDEKICK, 27)], 5000, 0),
    87:  ("091", "Red (Unreleased)", "Tele-Driver Spin", "Finishing Move",
          [(CAT_WEAPON, 41), (CAT_SIDEKICK, 28)], 5000, 0),
    89:  ("092", "Red (Unreleased)", "Total Drain", "Finishing Move",
          [(CAT_GEN, 6)], 5000, 1),
    91:  ("093", "Red (Unreleased)", "Irresistible Force", "Finishing Move",
          [(CAT_WEAPON, 28), (CAT_SIDEKICK, 3)], 5000, 0),
    93:  ("094", "Red (Unreleased)", "Head Crush", "Finishing Move",
          [(CAT_SHIP, 13), (CAT_SIDEKICK, 22)], 5000, 0),
    94:  ("095", "Red (Unreleased)", "Toxic Spew", "Finishing Move",
          [(CAT_WEAPON, 24), (CAT_SIDEKICK, 5)], 5000, 0),
    96:  ("096", "Red (Unreleased)", "Throat-Rip", "Finishing Move",
          [(CAT_WEAPON, 25), (CAT_WEAPON, 26)], 5000, 0),
    98:  ("097", "Red (Unreleased)", "Thermonuclear Holocaust", "Finishing Move",
          [(CAT_WEAPON, 47), (CAT_SIDEKICK, 12)], 7500, 0),
    101: ("098", "Red (Unreleased)", "Dead Man's Hands", "Finishing Move",
          [(CAT_SHIP, 18), (CAT_WEAPON, 36)], 7500, 0),
    104: ("099", "Red (Unreleased)", "Super Shield", "Defense MOD",
          [(CAT_SHIELD, 11)], 5000, 1),
    105: ("100", "Red (Unreleased)", "Auto Jump", "Defense MOD",
          [(CAT_SIDEKICK, 24)], 5000, 0),
    109: ("101", "Red (Unreleased)", "Reflective Mode", "Attack MOD",
          [(CAT_WEAPON, 40)], 5000, 0),
    111: ("102", "Red (Unreleased)", "Super Speed", "Attack MOD",
          [(CAT_SHIP, 2)], 5000, 0),
}

# === VALIDATION ===
assert set(CARDS.keys()) == set(range(1, 120)), f"Missing RFID IDs: {set(range(1, 120)) - set(CARDS.keys())}"

all_locked = set()
for i in SHIPS:
    if (CAT_SHIP, i) not in STARTERS: all_locked.add((CAT_SHIP, i))
for i in GENS:
    if (CAT_GEN, i) not in STARTERS: all_locked.add((CAT_GEN, i))
for i in SHIELDS:
    if (CAT_SHIELD, i) not in STARTERS: all_locked.add((CAT_SHIELD, i))
for i in WEAPONS:
    if (CAT_WEAPON, i) not in STARTERS: all_locked.add((CAT_WEAPON, i))
for i in SIDEKICKS:
    if (CAT_SIDEKICK, i) not in STARTERS: all_locked.add((CAT_SIDEKICK, i))

booster_unlocks = set()
booster_count = 0
for cid, (pno, rar, name, ctype, unlocks, cash, armor) in CARDS.items():
    if "Unreleased" not in rar and "Promo" not in rar:
        booster_count += 1
        for u in unlocks:
            booster_unlocks.add(u)

missing = all_locked - booster_unlocks
assert not missing, f"Items NOT unlocked by standard Booster/Starter Black Series cards (#001-#057): {[(CAT_NAMES[c], i, item_name(c,i)) for c,i in sorted(missing)]}"
print(f"VERIFIED: All {len(all_locked)} locked Tyrian 2000 shop items are unlockable by ONLY the {booster_count} standard Booster/Starter Black Series cards (#001-#057)!")
print(f"VERIFIED: All {len(CARDS)} X-Men RFID cards (IDs 1..119) mapped!")

# === GENERATE C TABLE (src/hyperscan/hs_rfid_table.inc) ===
def sort_key_released(item):
    cid, (pno, rar, name, ctype, unlocks, cash, armor) = item
    if pno == "P01":
        return (1, 999)
    return (0, int(pno))

released_items = [(cid, v) for cid, v in CARDS.items() if "Unreleased" not in v[1]]
released_items.sort(key=sort_key_released)
unrel_items = [(cid, v) for cid, v in CARDS.items() if "Unreleased" in v[1]]
unrel_items.sort(key=lambda x: x[0])

def short_rarity(rar):
    if "Starter" in rar:
        return "ST"
    if "Promo" in rar:
        return "PR"
    if "Ultra" in rar:
        return "UL"
    if "Rare" in rar:
        return "RA"
    if "Common" in rar:
        return "CM"
    return "RD"

inc_lines = [
    "/* AUTO-GENERATED by tools/gen_rfid_table.py - DO NOT EDIT BY HAND */",
    "static const hs_xmen_card_t k_xmen_cards[119] = {",
]
for cid in range(1, 120):
    pno, rar, name, ctype, unlocks, cash, armor = CARDS[cid]
    u = list(unlocks) + [(0, 0)] * (3 - len(unlocks))
    esc_name = name.replace('"', '\\"')
    srar = short_rarity(rar)
    inc_lines.append(
        f'\t{{ {cid:3d}, "{pno}", "{srar}", "{esc_name}", '
        f'{{ {{ {u[0][0]}, {u[0][1]} }}, {{ {u[1][0]}, {u[1][1]} }}, {{ {u[2][0]}, {u[2][1]} }} }}, '
        f'{cash}, {armor} }},'
    )
inc_lines.append("};")
inc_lines.append("")
inc_lines.append(f"#define HS_XMEN_RELEASED_COUNT {len(released_items)}u")
guide_ids = [cid for cid, _ in released_items] + [cid for cid, _ in unrel_items]
inc_lines.append("static const uint8_t k_xmen_guide_order[119] = {")
for i in range(0, len(guide_ids), 16):
    chunk = ", ".join(f"{x:3d}" for x in guide_ids[i:i+16])
    inc_lines.append(f"\t{chunk},")
inc_lines.append("};")

out_inc = pathlib.Path("/home/antigravity/hypertyrian/opentyrian/src/hyperscan/hs_rfid_table.inc")
out_inc.write_text("\n".join(inc_lines) + "\n")
print(f"Wrote {out_inc}")

# === GENERATE RFID_CARDS.TXT ===
txt = []
txt.append("==============================================================================")
txt.append("                  HYPERTYRIAN v1.0 - X-MEN RFID CARD GUIDE")
txt.append("==============================================================================")
txt.append("")
txt.append("HyperTyrian reads official Mattel HyperScan 'X-Men' IntelliCards (Game ID 3)")
txt.append("in strictly READ-ONLY mode - your cards are NEVER modified or overwritten.")
txt.append("")
txt.append("HOW SHOP UNLOCKS WORK:")
txt.append("  - Basic starter equipment is available immediately from the start:")
txt.append("      * Ship      : USP Talon")
txt.append("      * Front Gun : Pulse-Cannon, Vulcan Cannon")
txt.append("      * Rear Gun  : Multi-Cannon (Rear)")
txt.append("      * Generator : Standard MR-9")
txt.append("      * Shields   : Structural Integrity Field, Advanced Integrity Field")
txt.append("      * Sidekick  : Mini-Missile")
txt.append("  - All 105 other Tyrian 2000 ships, weapons, shields, generators, and")
txt.append("    sidekicks are HIDDEN in the shop until unlocked by tapping their")
txt.append("    matching X-Men card on the HyperScan scanner (in the Shop, menus, or")
txt.append("    even mid-flight!). Once unlocked, they immediately appear in their")
txt.append("    shop category regardless of which planet or episode you are on!")
txt.append("  - All 105 locked items can be unlocked using ONLY the 57 standard")
txt.append("    Booster/Starter Black Series X-Men cards (Printed #001-#057) —")
txt.append("    nothing is locked behind the Toys R Us Promo card P01!")
txt.append("  - If you DO own Promo P01 (Ultimate Lady Deathstrike, xmen032), it")
txt.append("    grants a special mega-bonus: +20,000 CR + Full Armor/Shield Restore")
txt.append("    (up to 3x per session) plus instant unlocks of Rum Bottle, Dragon")
txt.append("    Flame, and Protron Cannon Tangerine!")
txt.append("  - Card rarity directly correlates to gear power:")
txt.append("      * Starter (1-Dot, #001-#006) : Early-game ships, guns, shields, gens")
txt.append("      * Common  (1-Dot, ■)         : Mid-tier weapons, ships & sidekicks")
txt.append("      * Rare    (2-Dot, ■■)        : High-tier ships, weapons & shields")
txt.append("      * Ultra   (3-Dot, ■■■)       : Endgame ships (Nort Ship, SuperCarrot,")
txt.append("                                     Stalker-C/21.126), Gravitron, RailGun")
txt.append("      * Promo   (P01)              : Mega Bonus (+20,000 CR + Full Heal)")
txt.append("  - Unlocks are saved automatically to your USB flash drive (HYPRRFID.DAT)")
txt.append("    if connected, and remain active in RAM for the whole session.")
txt.append("")
txt.append("CASH & ARMOR RESTORE CARDS (UP TO 3 USES PER SESSION PER CARD):")
txt.append("  - Selected cards also grant instant Bonus Credits (2,500 to 20,000 CR)")
txt.append("    and/or Full Armor + Shield Restoration (tap mid-flight or in shop!).")
txt.append("  - Each bonus card can be used up to 3 times per play session (charges")
txt.append("    reset when you restart the console).")
txt.append("")
txt.append("==============================================================================")
txt.append("SECTION 1: PHYSICALLY RELEASED X-MEN BLACK SERIES + PROMO CARDS (58 CARDS)")
txt.append("==============================================================================")
txt.append(f"{'Prnt#':<6} {'RFID':<8} {'Rarity':<16} {'Card Name':<28} {'Unlocks & Session Bonuses (3x/session)'}")
txt.append("-" * 118)

for cid, (pno, rar, name, ctype, unlocks, cash, armor) in released_items:
    effects = [f"{CAT_NAMES[c]}: {item_name(c, i)}" for c, i in unlocks]
    if cash > 0:
        effects.append(f"+{cash:,} Cash (3x/sess)")
    if armor:
        effects.append("Restore Armor+Shield (3x/sess)")
    txt.append(f"{pno:<6} xmen{cid:03d}  {rar:<16} {name:<28} {'; '.join(effects)}")

txt.append("")
txt.append("==============================================================================")
txt.append("SECTION 2: UNRELEASED RED SERIES / ALTERNATE ULTIMATE CARDS (61 CARDS)")
txt.append("  (Supported for MAME / Flick emulators and custom-programmed Topaz tags)")
txt.append("==============================================================================")
txt.append(f"{'Plan#':<6} {'RFID':<8} {'Card Type':<18} {'Card Name':<28} {'Unlocks & Session Bonuses (3x/session)'}")
txt.append("-" * 118)

unrel_items = [(cid, v) for cid, v in CARDS.items() if "Unreleased" in v[1]]
unrel_items.sort(key=lambda x: x[0])

for cid, (pno, rar, name, ctype, unlocks, cash, armor) in unrel_items:
    effects = [f"{CAT_NAMES[c]}: {item_name(c, i)}" for c, i in unlocks]
    if cash > 0:
        effects.append(f"+{cash:,} Cash (3x/sess)")
    if armor:
        effects.append("Restore Armor+Shield (3x/sess)")
    txt.append(f"{pno:<6} xmen{cid:03d}  {ctype:<18} {name:<28} {'; '.join(effects)}")

dist_dir = pathlib.Path("/home/antigravity/hypertyrian/dist")
dist_dir.mkdir(parents=True, exist_ok=True)
out_txt = dist_dir / "RFID_CARDS.TXT"
out_txt.write_text("\r\n".join(txt) + "\r\n")
print(f"Wrote {out_txt} ({len(txt)} lines)")
