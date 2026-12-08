"""Area names for places, by map and position."""
AREA = {'m10_00_00_00': 'the Depths', 'm10_01_00_00': 'Undead Burg', 'm10_02_00_00': 'Firelink Shrine',
        'm11_00_00_00': 'the Painted World of Ariamis', 'm12_00_00_01': 'Darkroot Garden', 'm13_00_00_00': 'the Catacombs',
        'm13_01_00_00': 'the Tomb of the Giants', 'm13_02_00_00': 'the Great Hollow', 'm14_00_00_00': 'Blighttown',
        'm14_01_00_00': 'the Demon Ruins', 'm15_00_00_00': 'Sen\'s Fortress', 'm15_01_00_00': 'Anor Londo',
        'm16_00_00_00': 'New Londo Ruins', 'm17_00_00_00': 'the Duke\'s Archives', 'm18_00_00_00': 'the Kiln of the First Flame',
        'm18_01_00_00': 'the Northern Undead Asylum', 'm12_01_00_00': 'Oolacile', 'm13_02_00_00': 'the Great Hollow'}
def area_name(mid, p):
    if mid == 'm10_01_00_00' and p[2] > 30: return 'Undead Parish'
    if mid == 'm14_01_00_00' and p[0] > 400: return 'Lost Izalith'
    if mid == 'm13_02_00_00' and p[1] < -350: return 'Ash Lake'
    if mid == 'm17_00_00_00' and p[2] > 750: return 'the Crystal Cave'
    if mid == 'm12_00_00_01' and p[2] < -200: return 'Darkroot Basin'
    return AREA[mid]
