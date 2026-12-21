#!/usr/bin/env python3
"""A demo Channels DVR server with made-up data, for screenshots and tests of the apps.

All channels, programs, logos and images are made up. The server changes nothing: PUT, POST and
DELETE requests get an empty answer. The stream of each channel and recording is color bars that
ffmpeg makes.

Usage: python3 demo_server.py [--port 18089] [--bind 127.0.0.1] [--extra-channels N] [--hours H]
                             [--log-requests] [--keep-alive]

GET /test/events?type=jobs.created&count=5&interval_ms=100 sends events to the open event streams.
GET /test/delay?path=/api/v1/episodes&seconds=3 makes the answers for a path wait. 0 seconds ends it.
"""
import argparse, json, os, queue, re, subprocess, sys, threading, time, zlib
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from urllib.parse import urlparse, parse_qs

HERE = os.path.dirname(os.path.abspath(__file__))
# The address that the client used, for the URLs of the logos and the images.
_request = threading.local()


def base():
    return getattr(_request, "base", "http://127.0.0.1:18089")

# number, name, logo id, hd, favorite, list of (minutes, title, episode, summary, genres, categories, rating)
S = "Series"; M = "Movie"; N = "News"; SP = "Sports"
CH = [
 ("2.1", "LANTERN", "lantern", True, True, [
   (60, "Morning Lantern", "", "Local stories, weather and a look at the day ahead.", ["News"], ["Series", N], "TV-G"),
   (30, "The Kitchen Table", "Winter Soups", "Three cooks share soups that feed a crowd for less.", ["Cooking"], ["Episode", S], "TV-G"),
   (30, "Fix It Saturday", "The Squeaky Stair", "A 1920s staircase gets new life without new wood.", ["Home improvement"], ["Episode", S], "TV-G"),
   (60, "Harbor Lights", "The Fog Bell", "A missing boat and an old bell bring the town together.", ["Drama"], ["Episode", S], "TV-PG"),
   (60, "Quiz Night Live", "", "Two families answer questions about everyday life.", ["Game show"], ["Series"], "TV-G"),
   (120, "Evening News", "", "", ["News"], ["Series", N], "TV-G")]),
 ("4.1", "HARBOR 4", "harbor", True, False, [
   (30, "Harbor 4 News at Noon", "", "Headlines, traffic and weather.", ["News"], ["Series", N], "TV-G"),
   (60, "The Long Coast", "Low Tide", "Marine biologists follow crabs across the tidal flats.", ["Nature", "Documentary"], ["Episode", S], "TV-G"),
   (30, "Market Day", "Peaches", "Growers explain how a peach goes from tree to stand.", ["Food"], ["Episode", S], "TV-G"),
   (90, "Night Shift", "Second Chances", "Dr. Vale treats a patient she knew from school.", ["Drama", "Medical"], ["Episode", S], "TV-14"),
   (60, "Off the Map", "Hidden Valleys", "A road trip through towns that no longer have a post office.", ["Travel"], ["Episode", S], "TV-G"),
   (150, "Late Show Rerun", "", "", ["Talk"], ["Series"], "TV-PG")]),
 ("5.1", "MERIDIAN", "meridian", True, False, [
   (90, "Meridian Mornings", "", "Talk, cooking and music.", ["Talk"], ["Series"], "TV-PG"),
   (60, "Case Files", "The Third Key", "A locked room and three keys. Only two are accounted for.", ["Crime drama"], ["Episode", S], "TV-14"),
   (60, "Case Files", "Cold Coffee", "A diner owner is the only witness to a theft.", ["Crime drama"], ["Episode", S], "TV-14"),
   (30, "Two Doors Down", "The Fence", "Neighbors argue about who owns a hedge.", ["Sitcom"], ["Episode", S], "TV-PG"),
   (30, "Two Doors Down", "Garage Sale", "Gary sells something that was not his.", ["Sitcom"], ["Episode", S], "TV-PG"),
   (150, "Meridian Movie: The Clockmaker", "", "A young apprentice learns that the town clock hides a secret.", ["Adventure", "Family"], [M], "PG")]),
 ("7.1", "SUMMIT", "summit", True, True, [
   (60, "Summit Today", "", "News and weather.", ["News"], ["Series", N], "TV-G"),
   (120, "College Basketball", "Northern vs. Eastfield", "From the Fieldhouse Arena.", ["Basketball"], [SP], "TV-G"),
   (30, "Scoreboard", "", "Highlights and scores.", ["Sports talk"], ["Series", SP], "TV-G"),
   (60, "Trail Mix", "Ridge Runner", "Hikers attempt a ridge trail in one day.", ["Outdoors"], ["Episode", S], "TV-G"),
   (180, "Summit Saturday Movie", "", "", ["Drama"], [M], "PG-13")]),
 ("9.1", "BLUEBIRD", "bluebird", True, False, [
   (30, "Bluebird Classics", "", "Short films from the archive.", ["Classic"], ["Series"], "TV-G"),
   (90, "The Last Train North", "", "Strangers share a night train during a winter storm.", ["Mystery", "Classic"], [M], "NR"),
   (60, "Sketchbook", "Watercolor Skies", "Paint a sunset in four steps.", ["Art", "How-to"], ["Episode", S], "TV-G"),
   (30, "Sketchbook", "Pencil Portraits", "Light and shadow on the human face.", ["Art", "How-to"], ["Episode", S], "TV-G"),
   (120, "Radio Days Revisited", "", "Stories of the families who built early radio.", ["Documentary", "History"], ["Series"], "TV-PG"),
   (90, "Bluebird Classics", "", "", ["Classic"], ["Series"], "TV-G")]),
 ("11.1", "NORTHSTAR", "northstar", True, False, [
   (60, "Northstar Weather Now", "", "Forecasts for the region every ten minutes.", ["Weather"], ["Series", N], "TV-G"),
   (60, "Storm Chasers Diary", "Spring Lines", "A team tracks a line of storms across the plains.", ["Weather", "Documentary"], ["Episode", S], "TV-G"),
   (60, "Northstar Weather Now", "", "Forecasts for the region every ten minutes.", ["Weather"], ["Series", N], "TV-G"),
   (60, "Under the Ice", "", "Divers explore a frozen lake in the far north.", ["Nature"], ["Episode", S], "TV-G"),
   (240, "Northstar Weather Now", "", "", ["Weather"], ["Series", N], "TV-G")]),
 ("13.1", "COPPERLINE", "copperline", True, True, [
   (60, "Iron Valley", "The Strike", "Miners decide whether to walk out before winter.", ["Drama", "Historical"], ["Episode", S], "TV-14"),
   (60, "Iron Valley", "Smoke", "A fire at the lower shaft changes everything.", ["Drama", "Historical"], ["Episode", S], "TV-14"),
   (60, "Iron Valley", "Payday", "Rosa finds the ledger that the company hid.", ["Drama", "Historical"], ["Episode", S], "TV-14"),
   (60, "Iron Valley", "The Vote", "The town votes on the new contract.", ["Drama", "Historical"], ["Episode", S], "TV-14"),
   (180, "Copperline Marathon", "", "", ["Drama"], ["Series"], "TV-14")]),
 ("20", "DRIFTWOOD", "driftwood", True, False, [
   (105, "Saltwater Summer", "", "Three cousins run the family boat rental for one last summer.", ["Comedy", "Romance"], [M], "PG"),
   (120, "The Cartographer", "", "A mapmaker finds an island that should not exist.", ["Adventure"], [M], "PG-13"),
   (95, "Paper Planes", "", "A retired pilot teaches his grandson to fly.", ["Drama", "Family"], [M], "PG"),
   (110, "Midnight at the Marlowe", "", "A hotel detective has one night to find a stolen ring.", ["Mystery"], [M], "PG-13")]),
 ("22", "KESTREL KIDS", "kestrel", True, False, [
   (30, "Pip and Pebble", "The Big Puddle", "Pip finds the biggest puddle in the park.", ["Children"], ["Episode", S], "TV-Y"),
   (30, "Robo Ranch", "Tractor Trouble", "The robots must fix the tractor before rain.", ["Children", "Animated"], ["Episode", S], "TV-Y7"),
   (30, "Robo Ranch", "Chicken Count", "Ten chickens. Nine in the coop.", ["Children", "Animated"], ["Episode", S], "TV-Y7"),
   (30, "Science Shed", "Magnets", "Why some things stick and others do not.", ["Children", "Educational"], ["Episode", S], "TV-G"),
   (60, "Kestrel Kids Movie: Moon Bus", "", "A school bus takes a wrong turn into orbit.", ["Children", "Animated"], [M], "G"),
   (240, "Pip and Pebble", "", "", ["Children"], ["Series"], "TV-Y")]),
 ("30", "GRANITE", "granite", True, False, [
   (30, "Open Mic", "", "New comedians, five minutes each.", ["Comedy", "Stand-up"], ["Series"], "TV-14"),
   (30, "Office Hours", "The Printer", "The printer works for one person only.", ["Sitcom"], ["Episode", S], "TV-PG"),
   (30, "Office Hours", "Team Lunch", "Nobody agrees on where to eat.", ["Sitcom"], ["Episode", S], "TV-PG"),
   (60, "Late Laughs", "", "", ["Comedy", "Talk"], ["Series"], "TV-14"),
   (270, "Granite Comedy Block", "", "", ["Comedy"], ["Series"], "TV-14")]),
 ("31", "FIELDHOUSE", "fieldhouse", True, True, [
   (60, "Pregame Live", "", "Analysis before the match.", ["Sports talk"], ["Series", SP], "TV-G"),
   (120, "Pro Soccer", "Harbor City vs. Ridgeway", "League match.", ["Soccer"], [SP], "TV-G"),
   (30, "Postgame", "", "", ["Sports talk"], ["Series", SP], "TV-G"),
   (90, "Bowling Classic", "Final Round", "", ["Bowling"], [SP], "TV-G"),
   (180, "Fieldhouse Replay", "", "", ["Sports"], [SP], "TV-G")]),
 ("40", "ORCHARD", "orchard", True, False, [
   (30, "Ten Minute Meals", "Pantry Pasta", "Dinner from what is already in the cupboard.", ["Cooking"], ["Episode", S], "TV-G"),
   (30, "Ten Minute Meals", "Breakfast for Dinner", "Eggs three ways.", ["Cooking"], ["Episode", S], "TV-G"),
   (60, "Bake Off at the Barn", "Pies", "Five bakers. One oven. Forty minutes.", ["Cooking", "Competition"], ["Episode", S], "TV-G"),
   (60, "Street Food Atlas", "Night Markets", "The best snacks after dark.", ["Food", "Travel"], ["Episode", S], "TV-G"),
   (240, "Orchard Weekend", "", "", ["Cooking"], ["Series"], "TV-G")]),
 ("44", "ATLAS", "atlas", False, False, [
   (60, "Slow Roads", "Coast to Coast", "Small highways and big views.", ["Travel"], ["Episode", S], "TV-G"),
   (60, "Rail Journeys", "Mountain Line", "A historic railway climbs above the clouds.", ["Travel"], ["Episode", S], "TV-G"),
   (60, "Island Hopping", "", "", ["Travel"], ["Episode", S], "TV-G"),
   (240, "Atlas Overnight", "", "", ["Travel"], ["Series"], "TV-G")]),
 ("50", "SIGNAL NEWS", "signal", True, False, [
   (60, "Signal Midday", "", "National headlines and analysis.", ["News"], ["Series", N], "TV-G"),
   (60, "The Briefing", "", "Interviews with the people in the news.", ["News", "Talk"], ["Series", N], "TV-G"),
   (60, "Signal Tonight", "", "", ["News"], ["Series", N], "TV-G"),
   (240, "Signal Overnight", "", "", ["News"], ["Series", N], "TV-G")]),
]

def slug(t):
    return re.sub(r"[^a-z0-9]+", "-", t.lower()).strip("-")

def anchor():
    t = int(time.time())
    return t - t % 1800 - 3600  # One hour before the current half hour.

# The size of the guide. --extra-channels and --hours change it for load tests.
OPTS = {"extra_channels": 0, "hours": 10, "log_requests": False, "delays": {}}
# The queues of the open event streams.
_listeners = []
_listeners_lock = threading.Lock()
_cache = {}

def channels():
    """The channels of CH, then the extra channels. An extra channel copies the programs of a channel of CH."""
    out = list(CH)
    for k in range(OPTS["extra_channels"]):
        num, name, logo, hd, fav, progs = CH[k % len(CH)]
        out.append((f"{100 + k}.1", f"TEST{k}", logo, hd, False, progs))
    return out

def build():
    start = anchor()
    key = (start, base())
    if key not in _cache:
        _cache.clear()
        _cache[key] = make_guide(start)
    return _cache[key]

def make_guide(start):
    out, img = [], 0
    for idx, (num, name, logo, hd, fav, progs) in enumerate(channels()):
        airings, t, i = [], start - (idx % 3) * 900, 0
        while t < start + OPTS["hours"] * 3600:
            mins, title, ep, summ, genres, cats, rating = progs[i % len(progs)]
            img += 1
            a = {"Source": "tms", "Channel": num, "Time": t, "Duration": mins * 60, "Title": title,
                 "EpisodeTitle": ep, "Summary": summ, "FullSummary": summ,
                 "Image": f"{base()}/images/{slug(title)}.jpg", "Categories": cats, "Genres": genres,
                 "Tags": ["CC", "HD 1080i"] if hd else ["CC"], "ContentRating": rating,
                 "SeriesID": f"s{zlib.crc32(title.encode()) % 100000}", "ProgramID": f"EP{idx:02d}{i:04d}"}
            if "Episode" in cats:
                a["SeasonNumber"], a["EpisodeNumber"] = 2, 3 + i
                a["OriginalDate"] = "2026-10-0%d" % (1 + i % 9)
            if M in cats:
                a["ReleaseYear"] = 2019 + i % 6
            airings.append(a)
            t += mins * 60
            i += 1
        out.append({"Channel": {"ChannelID": num, "DeviceID": "FAKE01", "Number": num, "Name": name,
                                "CallSign": name, "Image": f"{base()}/logos/{logo}.png", "HD": hd,
                                "Hidden": False, "Favorite": fav}, "Airings": airings})
    return out

def guide(t0, dur):
    res = []
    for g in build():
        a = [x for x in g["Airings"] if x["Time"] + x["Duration"] > t0 and x["Time"] < t0 + dur]
        res.append({"Channel": g["Channel"], "Airings": a})
    return res

def jobs():
    g = build()
    picks = [(3, 1), (6, 2), (1, 3), (10, 1)]  # Channel index, airing index.
    res = []
    for n, (ci, ai) in enumerate(picks):
        a = g[ci]["Airings"][ai]
        res.append({"ID": f"{a['Time']}-{n}", "Name": a["Title"], "Time": a["Time"], "Duration": a["Duration"],
                    "Channels": [a["Channel"]], "RuleID": "1" if ci == 6 else "", "FileID": "", "Skipped": False,
                    "Failed": False, "Error": "", "Airing": a})
    return res

SHOWS = [("iron", "Iron Valley", 6), ("harbor", "Harbor Lights", 4), ("robo", "Robo Ranch", 5), ("long", "The Long Coast", 3)]

def shows():
    now = int(time.time() * 1000)
    return [{"id": sid, "name": nm, "summary": "A made-up show.", "image_url": f"{base()}/images/p{k + 3}.jpg",
             "genres": ["Drama"], "categories": ["Series"], "episode_count": n, "number_unwatched": n - 1,
             "last_recorded_at": now - k * 86400000, "created_at": now - 30 * 86400000} for k, (sid, nm, n) in enumerate(SHOWS)]

def episodes(show=None):
    now = int(time.time() * 1000)
    res = []
    for k, (sid, nm, n) in enumerate(SHOWS):
        if show and sid != show:
            continue
        for e in range(n):
            res.append({"id": f"{sid}{e}", "show_id": sid, "title": nm, "episode_title": f"Episode {e + 1}",
                        "season_number": 1, "episode_number": e + 1, "summary": "A made-up episode.",
                        "image_url": f"{base()}/images/p{(k * 7 + e) % 30 + 1}.jpg", "duration": 3540,
                        "playback_time": 900 if e == 1 else 0, "watched": e == 0, "completed": True, "processed": True,
                        "commercials": [600, 780, 1500, 1680], "channel": "13.1", "content_rating": "TV-14",
                        "original_air_date": "2026-10-01", "created_at": now - (k * 5 + e) * 86400000})
    return res

def search_groups(text):
    """The shows of the guide whose title has the text, one group for each series."""
    text = text.strip().lower()
    res, seen = [], set()
    if not text:
        return res
    for g in build():
        for a in g["Airings"]:
            if text in a["Title"].lower() and a["SeriesID"] not in seen:
                seen.add(a["SeriesID"])
                res.append({"ID": a["SeriesID"], "Name": a["Title"]})
    return res

def group_airings(group_id):
    """The airings of a series that have not ended, in time order."""
    now = int(time.time())
    res = []
    for g in build():
        for a in g["Airings"]:
            if a["SeriesID"] == group_id and a["Time"] + a["Duration"] > now:
                res.append(dict(a, Channels=[a["Channel"]]))
    res.sort(key=lambda a: (a["Time"], a["Channel"]))
    return {"airings": res}

class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    def log_message(self, *a): pass
    def setup(self):
        super().setup()
        if OPTS.get("log_requests"):
            sys.stderr.write("CONNECTION\n"); sys.stderr.flush()
    def read_body(self):
        """Reads the request body. With keep-alive, a body that stays unread breaks the next request."""
        length = int(self.headers.get("Content-Length") or 0)
        if length:
            self.rfile.read(length)
    def open_ended(self, ctype):
        """Starts an answer without a length. The connection closes at its end."""
        self.send_response(200); self.send_header("Content-Type", ctype)
        self.send_header("Connection", "close"); self.end_headers()
        self.close_connection = True
    def send_json(self, obj):
        body = json.dumps(obj).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def send_file(self, path, ctype):
        if not os.path.isfile(path):
            self.send_error(404); return
        data = open(path, "rb").read()
        self.send_response(200); self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data))); self.end_headers(); self.wfile.write(data)
    def stream(self, label):
        self.open_ended("video/mp2t")
        cmd = ["ffmpeg", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "smptehdbars=size=1280x720:rate=30",
               "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000",
               "-c:v", "mpeg2video", "-b:v", "6M", "-c:a", "aac", "-f", "mpegts", "-"]
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE)
        try:
            while True:
                chunk = p.stdout.read(65536)
                if not chunk: break
                self.wfile.write(chunk)
        except Exception:
            pass
        finally:
            p.kill()
    def events(self):
        """The event stream: a hello event, then the events of /test/events. The data never changes."""
        self.open_ended("application/json")
        q = queue.Queue()
        with _listeners_lock:
            _listeners.append(q)
        try:
            self.wfile.write(json.dumps({"Type": "hello", "Name": "Demo Server"}).encode() + b"\n")
            self.wfile.flush()
            while True:
                try:
                    event = q.get(timeout=60)
                except queue.Empty:
                    continue
                self.wfile.write(json.dumps(event).encode() + b"\n")
                self.wfile.flush()
        except Exception:
            pass
        finally:
            with _listeners_lock:
                _listeners.remove(q)
    def test_events(self, q):
        """Sends events to the open event streams, for tests of the live updates."""
        kind = q.get("type", ["jobs.created"])[0]
        count = int(q.get("count", ["1"])[0])
        interval = int(q.get("interval_ms", ["0"])[0]) / 1000
        for n in range(count):
            with _listeners_lock:
                for listener in _listeners:
                    listener.put({"Type": kind, "Name": f"test{n}"})
            if interval:
                time.sleep(interval)
        return self.send_json({"sent": count})
    def do_GET(self):
        _request.base = "http://" + (self.headers.get("Host") or "127.0.0.1:18089")
        u = urlparse(self.path); q = parse_qs(u.query); p = u.path
        if OPTS.get("log_requests"):
            sys.stderr.write("GET " + self.path + "\n"); sys.stderr.flush()
        if p == "/test/events":
            return self.test_events(q)
        if p == "/test/delay":
            # The next answers for the path wait, for tests of slow requests. 0 seconds ends it.
            OPTS["delays"][q.get("path", [""])[0]] = float(q.get("seconds", ["0"])[0])
            return self.send_json({"delays": OPTS["delays"]})
        for path, seconds in list(OPTS["delays"].items()):
            if path and p.startswith(path) and seconds > 0:
                time.sleep(seconds)
        if p == "/status":
            return self.send_json({"name": "Demo Server", "version": "2026.12.01", "os": "linux", "arch": "amd64", "features": {}})
        if p == "/dvr":
            return self.send_json({"enabled": True, "busy": False, "clients": 0, "activity": {}, "stats": {"files": 18, "jobs": 4},
                                   "padding": {"start": "60", "end": "120"},
                                   "disk": {"free": 1240000000000, "total": 4000000000000, "used": 2760000000000}})
        if p == "/dvr/events/subscribe":
            return self.events()
        if p == "/dvr/guide/search/groups":
            return self.send_json(search_groups(q.get("q", [""])[0]))
        m = re.match(r"^/dvr/guide/airings/([^/]+)$", p)
        if m: return self.send_json(group_airings(m.group(1)))
        if p == "/api/v1/channels":
            return self.send_json([{"id": c[0], "number": c[0], "name": c[1], "logo_url": f"{base()}/logos/{c[2]}.png",
                                    "hd": c[3], "station_id": str(1000 + i)} for i, c in enumerate(CH)])
        if p == "/devices/ANY/guide/now":
            t = int(time.time()); return self.send_json(guide(t, 1))
        if p == "/devices/ANY/guide":
            t0 = int(q.get("time", [time.time()])[0]); dur = int(q.get("duration", [14400])[0])
            return self.send_json(guide(t0, dur))
        if p == "/dvr/jobs": return self.send_json(jobs())
        if p == "/dvr/rules":
            return self.send_json([{"ID": "1", "Name": "Iron Valley", "Image": f"{base()}/images/p3.jpg", "Paused": False, "NumJobs": 1}])
        if p == "/dvr/collections/channels":
            return self.send_json([{"slug": "weekend", "name": "Weekend", "items": ["2.1", "7.1", "20", "31"]}])
        if p.startswith("/dvr/collections/channels/"):
            return self.send_json({"slug": "weekend", "name": "Weekend", "items": ["2.1", "7.1", "20", "31"]})
        if p == "/api/v1/shows": return self.send_json(shows())
        m = re.match(r"^/api/v1/shows/([^/]+)/episodes$", p)
        if m: return self.send_json(episodes(m.group(1)))
        m = re.match(r"^/api/v1/shows/([^/]+)$", p)
        if m: return self.send_json(next((s for s in shows() if s["id"] == m.group(1)), {}))
        if p == "/api/v1/episodes": return self.send_json(episodes())
        if p.startswith("/logos/"): return self.send_file(os.path.join(HERE, "assets/logos", os.path.basename(p)), "image/png")
        if p.startswith("/images/"): return self.send_file(os.path.join(HERE, "assets/images", os.path.basename(p)), "image/jpeg")
        if p.endswith("/stream.mpg"): return self.stream(p)
        self.send_error(404)
    def do_PUT(self): self.read_body(); sys.stderr.write("PUT " + self.path + "\n"); sys.stderr.flush(); self.send_json({})
    def do_POST(self): self.read_body(); self.send_json({})
    def do_DELETE(self): self.read_body(); self.send_json({})

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="A demo Channels DVR server with made-up data.")
    parser.add_argument("--port", type=int, default=18089)
    parser.add_argument("--bind", default="127.0.0.1",
                        help="the address to listen on. Use 0.0.0.0 for other computers.")
    parser.add_argument("--extra-channels", type=int, default=0,
                        help="add this number of channels, for load tests of the guide.")
    parser.add_argument("--hours", type=int, default=10,
                        help="the hours of guide data from one hour before now.")
    parser.add_argument("--log-requests", action="store_true",
                        help="print the path of each GET request and a line for each new connection.")
    parser.add_argument("--keep-alive", action="store_true", help="use HTTP/1.1, so a client can use a connection again.")
    args = parser.parse_args()
    OPTS["log_requests"] = args.log_requests
    if args.keep_alive:
        H.protocol_version = "HTTP/1.1"
    OPTS["extra_channels"], OPTS["hours"] = args.extra_channels, args.hours
    print(f"Demo server on http://{args.bind}:{args.port}", flush=True)
    ThreadingHTTPServer.daemon_threads = True
    ThreadingHTTPServer((args.bind, args.port), H).serve_forever()
