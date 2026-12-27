"""Builds data/pro_players/pro_players.json from transcribed source tables.

Only values that the cited source actually showed are filled in; everything
else is null (rendered as "Unknown" in the app). Rows that came from
non-verbatim/secondary material are marked "unverified".

Run:  python -I tools/build_pro_db.py
"""
import json
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "data" / "pro_players" / "pro_players.json"

PROSETTINGS = {
    "name": "ProSettings.net - Rainbow Six Siege Pro Settings and Gear List",
    "url": "https://prosettings.net/lists/rainbow-six-siege/",
    "retrieved": "2026-12-03",
}
ESPORTSNET = {
    "name": "esports.net - R6 Pro Settings (Beaulo)",
    "url": "https://www.esports.net/wiki/guides/r6-pro-settings/",
    "retrieved": "2026-12-03",
}
GAMINGST = {
    "name": "gaming-st.com - R6 Siege pro sensitivity list (cites SensLab)",
    "url": "https://gaming-st.com/pc-games/r6siege-pro-sensitivity-settings/",
    "retrieved": "2026-12-03",
}

REGION = {
    "France": "Europe", "United Kingdom": "Europe", "Turkey": "Europe", "Denmark": "Europe",
    "Russia": "Europe", "Estonia": "Europe", "Netherlands": "Europe",
    "Brazil": "South America", "United States": "North America",
}

# player, team, country, dpi, h, v, ads, multiplier, fov, resolution, aspect, hz, win_sens
# (verbatim rows from the ProSettings.net list, page order)
PROSETTINGS_ROWS = """
BriD|Falcons Esports|France|400|6|6|1x:58/2.5x:87/3.5x:89/5x:105/12x:161|0.02|90|1920x1080|4:3|1000|6
Yuzus|Falcons Esports|United Kingdom|400|12|12|1x:28|0.02|84|1920x1080|4:3|1000|6
Solotov|Falcons Esports|Turkey|400|12|12|1x:28/2.5x:28/3.5x:28/5x:28/12x:28|0.02|84|1920x1080|4:3|1000|6
LikEfac|Falcons Esports|France|400|9|9||||1920x1080|16:9|1000|
Cyber|FaZe Clan|Brazil|800|10|10|1x:55/2.5x:55/3.5x:55/5x:55/12x:55||90|1920x1080|16:10|1000|6
VITAKING|FaZe Clan|Brazil|400|8|8|1x:31/2.5x:31/3.5x:31/5x:31/12x:31||90|1920x1080|16:9|1000|6
Soulz1|FaZe Clan|Brazil|400|9|9|1x:34/2.5x:48|0.02|90|1920x1080|4:3|2000|5
Cyber|FaZe Clan|Brazil|800|5|5|1x:35/2.5x:59|0.02|90|1920x1080|16:9|1000|6
Handyy|FaZe Clan|Brazil|400|9|9|1x:25/2.5x:49|0.02|90|1920x1080|4:3|1000|6
cameram4n|G2 Esports|Brazil|600|8|8|1x:35/2.5x:61/3.5x:62/5x:63/12x:67|0.02|90|1920x1080|16:9|1000|6
Doki|G2 Esports|United Kingdom|400|12|12|1x:24/2.5x:42/3.5x:42/5x:43/12x:65|0.02|84|1920x1080|4:3|1000|6
Alem4o|G2 Esports|Brazil|400|12|12|1x:31/2.5x:52/3.5x:54/5x:55/12x:84|0.02|90|1920x1080|3:2|1000|6
Shaiiko|G2 Esports|France|400|12|12|1x:35/2.5x:61|0.02|84|1920x1080|4:3|2000|6
Benjamaster|G2 Esports|Denmark|800|6|6|1x:58/2.5x:102/3.5x:103/5x:105/12x:161||90|1920x1080|3:2|1000|6
dan|Virtus.pro|Russia|1600|5|5|1x:32/2.5x:55/3.5x:56/5x:57/12x:87|0.02|90|1920x1080|4:3|1000|6
P4sh4|Virtus.pro|Russia|800|6|6|1x:58/2.5x:102/3.5x:103/5x:105/12x:161|0.02|90|1920x1080|4:3|1000|6
Always|Virtus.pro|Russia|400|10|10|1x:28/2.5x:48/3.5x:48/5x:50/12x:77||90|1920x1080|16:10|1000|6
ShepparD|Virtus.pro|Russia|800|9|9|1x:30/2.5x:51/3.5x:52/5x:52/12x:80|0.02|82|1920x1080|16:10|1000|6
karzheka|Virtus.pro|Estonia|1600|32|32|1x:38/2.5x:66/3.5x:67/5x:68/12x:104|0.002|90|1920x1080|4:3|500|3
Nesk|Team Liquid|Brazil|800|5|5|1x:30/2.5x:52/3.5x:52/5x:53/12x:65|0.02|84|1920x1080|4:3|1000|6
FelipoX|Team Liquid|Brazil|400|10|10|1x:28/2.5x:45/5x:63|0.002|90|1920x1080|3:2|2000|6
nade|Team Liquid|Brazil|400|10|10|1x:30/2.5x:49||90|1920x1080|4:3|1000|6
jv92|Team Liquid|Brazil|400|10|10|1x:28/2.5x:45/5x:63|0.002|90|1920x1080|4:3|2000|6
Herdsz|FURIA|Brazil|400|12|12|1x:24/2.5x:45/5x:63||90|1920x1080|3:2|4000|6
Kheyze|FURIA|Brazil|400|11|11|1x:29/2.5x:49/3.5x:49/5x:50/12x:50||84|1920x1080|4:3|4000|6
volpz|FURIA|Brazil|400|10|10|1x:28/2.5x:47/3.5x:52/5x:54/12x:84|||2560x1440|16:9|4000|6
Eddy|Cloud9||400|12|12|1x:35/2.5x:35/3.5x:35/5x:35/12x:35|0.02|84|1920x1080|4:3|1000|6
Centir|Cloud9||400|6|6|1x:35/2.5x:65|0.002|87|1920x1080|4:3|4000|6
Ewzy|Cloud9||400|8|8|1x:35/2.5x:35/3.5x:35/5x:35/12x:35|0.02|84|1920x1080|4:3|2000|6
Monk|Cloud9||400|12|12|1x:35/2.5x:45|0.002|90|1920x1080|4:3|2000|6
Panbazou|Cloud9||1600|34|34|1x:29/2.5x:54|0.002|87|1920x1080|4:3|1000|6
Deapek|Fnatic|Netherlands|800|5|5|1x:58/2.5x:98/3.5x:99/5x:101/12x:154|0.02|90|1920x1080|4:3|1000|6
Kendrew|Wolves Esports|United Kingdom|400|9|9|1x:51/2.5x:51/3.5x:51/5x:51/12x:51|0.02|84|1920x1080|4:3|1000|6
Paluh|w7m esports|Brazil|400|10|10|1x:28/2.5x:49/3.5x:49/5x:50/12x:77|0.02|88|1920x1080|4:3|1000|6
Mowwwgli|Twisted Minds|France|400|12|12|1x:40/2.5x:40/3.5x:40/5x:40/12x:40|0.002|84|1920x1080|4:3|1000|6
Lagonis|Wildcard Gaming|Brazil|400|9|9|1x:24/2.5x:60/3.5x:60/5x:60/12x:60|0.02|84|||1000|6
"""


def num(s, kind=float):
    s = s.strip()
    if not s:
        return None
    v = kind(float(s))
    return v


def slug(name, team, seen):
    base = re.sub(r"[^a-z0-9]+", "-", f"{name}-{team}".lower()).strip("-")
    candidate, i = base, 2
    while candidate in seen:
        candidate = f"{base}-{i}"
        i += 1
    seen.add(candidate)
    return candidate


def parse_ads(s):
    out = {}
    for part in filter(None, s.split("/")):
        scope, val = part.split(":")
        out[scope] = float(val) if "." in val else int(val)
    return out or None


def implausible(dpi, h, mult):
    """True when the published values give a cm/360 nobody plays with (same 5-150 cm range as the app)."""
    if None in (dpi, h, mult):
        return False
    cm = 914.4 / (dpi * h * (mult / 0.02) * 0.00572957795130823)
    return not 5 <= cm <= 150


players, seen = [], set()
for line in PROSETTINGS_ROWS.strip().splitlines():
    (name, team, country, dpi, h, v, ads, mult, fov, res, aspect, hz, win) = line.split("|")
    notes = []
    if name == "Cyber":
        notes.append("The source lists two FaZe Clan players named Cyber with different settings; both are shown exactly as listed.")
    if team == "Cloud9":
        notes.append("Country not recorded: the flag data for this row could not be read reliably.")
    if name == "Lagonis":
        notes.append("Resolution and aspect ratio were cut off in the retrieved copy of the source and are left unknown.")
    if not mult:
        notes.append("The source did not show a mouse multiplier, so cm/360 cannot be calculated.")
    if implausible(num(dpi, int), num(h), num(mult)):
        notes.append(f"The source lists a mouse multiplier of {mult}, which does not fit the other values, so it is left unknown.")
        mult = ""
    players.append({
        "id": slug(name, team, seen),
        "name": name,
        "team": team or None,
        "country": country or None,
        "region": REGION.get(country) if country else None,
        "dpi": num(dpi, int),
        "horizontal": num(h),
        "vertical": num(v),
        "multiplier": num(mult),
        "fov": num(fov),
        "aspectRatio": aspect or None,
        "resolution": res or None,
        "pollingRate": num(hz, int),
        "windowsSensitivity": num(win, int),
        "ads": parse_ads(ads),
        "verification": "sourced",
        "source": PROSETTINGS,
        "lastVerified": PROSETTINGS["retrieved"],
        "notes": " ".join(notes),
    })

players.append({
    "id": slug("Beaulo", "", seen),
    "name": "Beaulo",
    "team": None, "country": None, "region": None,
    "dpi": 400, "horizontal": 90.0, "vertical": 90.0, "multiplier": 0.002,
    "fov": 83.0, "aspectRatio": "4:3", "resolution": "1920x1080",
    "pollingRate": None, "windowsSensitivity": None, "ads": None,
    "verification": "sourced",
    "source": ESPORTSNET,
    "lastVerified": "2025-05-01",
    "notes": "Source article dated 2025-05-01; team not stated for these settings. Source lists a 240 Hz monitor. Per-scope ADS values on the source were unlabelled and are not included.",
})

# Secondary aggregate (single sensitivity value, axis not stated) -> unverified
for name, dpi, sens in [("Neptune", 1600, 2), ("Gaveni", 800, 4), ("Gunnar", 800, 5),
                        ("Dream", 800, 6), ("Snake", 400, 13), ("Ambi", 800, 12)]:
    players.append({
        "id": slug(name, "", seen),
        "name": name,
        "team": None, "country": None, "region": None,
        "dpi": dpi, "horizontal": float(sens), "vertical": None, "multiplier": None,
        "fov": None, "aspectRatio": None, "resolution": None,
        "pollingRate": None, "windowsSensitivity": None, "ads": None,
        "verification": "unverified",
        "source": GAMINGST,
        "lastVerified": "2026-10-10",
        "notes": "Secondary aggregate listing a single sensitivity value (axis and multiplier not stated). Not checked against a primary source.",
    })

doc = {
    "format": "r6studio-pro-db",
    "version": 1,
    "description": "Rainbow Six Siege professional player settings. Values are transcribed from the cited source; null means the source did not show the value. Add more players by dropping additional *.json files with the same format into this folder.",
    "players": players,
}
OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text(json.dumps(doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
print(f"wrote {len(players)} players -> {OUT}")
