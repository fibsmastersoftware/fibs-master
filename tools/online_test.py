"""End-to-end test of the FIBS client against a scripted test server (no fibs.com).

    python tools/online_test.py [path\\to\\FIBSMaster.exe]

Every scenario runs its own local server and its own copy of the program with an empty data folder,
several at a time (under a minute). It all happens on a hidden desktop (hidden.py): no window is ever seen.
The main promise checked: the program never rolls, doubles, answers, joins or invites by itself, and moves
only to bear off with no contact left (unless that is switched off),
and no engine works for the player while a FIBS match is on.
Exit code 0 = pass.
"""
import concurrent.futures
import ctypes
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from ctypes import wintypes

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hidden

hidden.run_hidden()  # before anything opens a window

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "Release", "FIBSMaster.exe")
KEEP = os.environ.get("FIBSMASTER_TEST_KEEP")  # a folder: pictures of the windows are kept there

user32 = ctypes.windll.user32
WM_KEYDOWN, WM_COMMAND, WM_APP_PICTURE = 0x100, 0x111, 0x8002
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
ctypes.windll.shcore.SetProcessDpiAwareness(2)  # real pixels, as the program sees them
GAME = ("roll", "double", "accept", "reject", "join", "move", "resign", "invite", "leave", "kibitz", "whisper", "say", "tell")


def board(me, opp, dice=(0, 0), can_move=0, my_off=0, name="Bob", length=7, turn=1, may_double=1):
    pts = [0] * 26
    for p, n in me.items():
        pts[p] = n
    for p, n in opp.items():
        pts[p] = -n
    f = ["board", "You", name, str(length), "0", "0"] + [str(v) for v in pts]
    f += [str(turn), str(dice[0]), str(dice[1]), "0", "0", "1", str(may_double), "1", "0", "1", "-1", "0", "25",
          str(my_off), "0", "0", "0", str(can_move), "0", "0", "0"]
    assert len(f) == 53
    return ":".join(f)


FORCED = ({10: 1}, {24: 15}, 14, (2, 1))   # one checker on our 10 point, 14 off; 2-1 is forced: 10/8/7
START = ({6: 5, 8: 3, 13: 5, 24: 2}, {1: 2, 12: 5, 17: 3, 19: 5}, 0, (3, 1))  # opening position, 3-1


class Server(threading.Thread):
    def __init__(self, script, pos, name):
        super().__init__(daemon=True)
        self.script, self.name, self.client = script, name, "JavaFIBS"
        self.me, self.opp, self.off, self.dice = pos
        self.rolled = script == "move"
        self.moved = script == "asleep"  # their turn, and they never roll
        self.over = False
        self.got = []
        self.extra = None
        self.ready = threading.Event()  # the scripted situation is on the client's screen
        self.sock = socket.socket()
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(1)
        self.port = self.sock.getsockname()[1]

    def board(self):
        dice = self.dice if self.rolled and not self.moved else (0, 0)
        return board(self.me, self.opp, dice, 2 if dice[0] else 0, self.off, self.name,
                     turn=-1 if self.moved else 0 if self.script == "join" else 1, may_double=0 if self.script == "silent" else 1)

    def run(self):
        self.sock.settimeout(20)
        try:
            while True:
                self.session()
        except OSError:
            pass

    def session(self):
        try:
            c, _ = self.sock.accept()
        except OSError:
            return self.sock.close()
        try:
            self.c = c
            c.settimeout(300)  # (a busy PC may think for more than half a minute: hanging up would start the turn afresh)
            c.sendall(b"login: ")
            buf = b""
            while True:
                data = c.recv(4096)
                if not data:
                    return
                buf += data
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    self.command(line.decode(errors="replace").strip())
        except OSError:
            pass
        finally:
            c.close()

    def send(self, *lines):
        for s in lines:
            self.c.sendall((s + "\r\n").encode())

    def command(self, cmd):
        self.got.append(cmd)
        send = self.send
        if cmd.startswith("login ") or cmd == "guest":
            send("1 tester 1700000000 localhost",
                 "2 tester 1 1 0 0 0 0 1 1 120 0 0 0 1 1500.00 1 1 0 0 0 UTC",
                 "5 %s - - 1 0 1600.00 900 0 1700000000 host %s -" % (self.name, self.client), "6")
            if self.script == "offline":
                self.ready.set()
                return
            if self.script == "watch":  # nothing of ours: two others play
                send("5 Dave Carol - 0 0 1700.00 300 0 1700000000 host JavaFIBS -", "6")
                send(*(self.extra or []))
                self.ready.set()
                return
            if self.script == "invite":
                send("%s wants to play a 7 point match with you." % self.name,
                     "Type 'join %s' to accept." % self.name)
                self.ready.set()
                return
            send("%s has joined you. Your running match was loaded." % self.name if self.script in ("resume", "asleep") else
                 "** Player %s has joined you for a 7 point match." % self.name,
                 "Starting a new game with %s." % self.name, self.board())
            time.sleep(0.3)
            if self.script == "move":
                send("%s rolls 6 and 2." % self.name, "someone rolls 5 and 5.",
                     "You roll %d and %d." % self.dice, "Please move 2 pieces.")
            elif self.script == "double":
                send("%s doubles. Type 'accept' or 'reject'." % self.name)
            elif self.script == "resign":
                send("%s wants to resign. You will win 1 point. Type 'accept' or 'reject'." % self.name)
            elif self.script == "join":
                send("%s wins the game and gets 1 point. Sorry." % self.name,
                     "Type 'join' if you want to play the next game, type 'leave' if you don't.")
            elif self.script.startswith("end_"):  # every way a match ends; FIBS may take an offer for us, with nothing sent
                over = "You win the 7 point match 7-0 ."
                send(*{"end_off": ["You win the game and get 7 points. Congratulations!", over],
                       "end_resign": ["%s wants to resign. You will win 7 points. Type 'accept' or 'reject'." % self.name, "You accept and win 7 points.", over],
                       "end_drop": ["%s doubles. Type 'accept' or 'reject'." % self.name, "You give up. %s wins 7 points." % self.name, "%s wins the 7 point match 7-0 ." % self.name],
                       "end_lost": ["%s wins the game and gets 7 points. Sorry." % self.name, "%s wins the 7 point match 7-0 ." % self.name],
                       "end_quit": ["%s wants to resign. You will win 7 points. Type 'accept' or 'reject'." % self.name, "** Player %s has left the game. The game was saved." % self.name],
                       "end_game": ["%s wants to resign. You will win 1 point. Type 'accept' or 'reject'." % self.name, "You accept and win 1 point.",
                                    "Type 'join' if you want to play the next game, type 'leave' if you don't."],
                       "end_line": ["%s doubles. Type 'accept' or 'reject'." % self.name]}[self.script])
                self.over = self.script != "end_line"
                if self.script == "end_line" and self.got.count(cmd) == 1:
                    self.ready.set()
                    time.sleep(1)
                    raise OSError
            elif self.script == "won":
                send("You win the game and get 7 points. Congratulations!", "You win the 7 point match 7-0 .")
            elif self.script == "drop" and self.got.count(cmd) < 3:  # the first two connections break
                self.ready.set()
                raise OSError
            elif self.script == "taken":
                send("It's your turn. Please roll or double")
            elif self.script == "chat":
                send("It's your turn. Please roll or double", "13 Carol hello everyone", "12 %s good luck" % self.name)
            elif self.script == "turn":
                send("It's your turn. Please roll or double")
            self.ready.set()
        elif cmd.startswith("invite "):  # as FIBS does: a pause between two invitations, then the new one counts
            if time.time() - getattr(self, "invited", 0) < 5:
                send("** Please wait for your last invitation to be accepted.")
            else:
                self.invited = time.time()
                send("** You invited %s to a %s point match." % tuple(cmd.split()[1:3]) if cmd.count(" ") > 1 else "** You invited %s to resume a saved match." % cmd.split()[1])
        elif cmd == "show saved":  # as the protocol's description shows it
            send(*(["  opponent          matchlength   score (your points first)", "**Erin                    5                2 -  1", "  Zed                unlimited             4 - 12"]
                   if self.script == "watch" or self.name == "Erin" else ["no saved games."]))
        elif cmd.startswith("watch "):
            send("You're now watching Carol.")
        elif cmd == "unwatch":
            send("You stop watching Carol.")
        elif cmd == "board" and self.script == "watch":
            theirs = board(*START[:2], name="Dave", may_double=1).replace("board:You:", "board:Carol:")
            send(theirs, "Carol rolls 3 and 1.", "Carol moves 8-5 6-5 .", board({6: 4, 5: 2, 8: 2, 13: 5, 24: 2}, START[1], name="Dave", turn=-1).replace("board:You:", "board:Carol:"),
                 "15 Dave nice roll", "14 Erin what a match", "Dave doubles.", "Carol accepts the double.", "Dave rolls 6 and 6.",
                 "Carol wins the 7 point match 7-0 ." if self.name == "Bob" else "score in 7 point match: Carol-0 Dave-0")
        elif cmd == "leave":
            self.over = True
            send("** You terminated the game. The game was saved.")
        elif cmd == "board":
            send("** You're not playing." if self.over else self.board())
        elif cmd == "double":
            send("You double. Please wait for %s to accept or reject." % self.name, "%s accepts the double." % self.name)
        elif cmd.startswith("kibitz "):
            send("19 " + cmd[7:], "** 3 users heard you.")
        elif cmd.startswith("whisper "):
            send("18 " + cmd[8:], "** But nobody heard you.")
        elif cmd.startswith("tell "):
            send("16 " + cmd[5:])
        elif cmd.startswith("shout "):
            send("17 " + cmd[6:])
        elif cmd.startswith("say "):
            send("16 %s %s" % (self.name, cmd[4:]))
        elif cmd == "roll":
            self.rolled = True
            send("You roll %d and %d." % self.dice)
        elif cmd.startswith("move"):
            self.moved = True
            send(self.board())


def window(pid, name="FIBSMaster"):
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(h, _):
        p = wintypes.DWORD()
        user32.GetWindowThreadProcessId(h, ctypes.byref(p))
        cls = ctypes.create_unicode_buffer(64)
        user32.GetClassNameW(h, cls, 64)
        if p.value == pid and cls.value == name:
            found.append(h)
        return True
    user32.EnumWindows(each, 0)
    return found[0] if found else None


def lobby_of(h):
    """The lobby: a child of the main window."""
    user32.FindWindowExW.restype = wintypes.HWND
    user32.FindWindowExW.argtypes = [wintypes.HWND, wintypes.HWND, wintypes.LPCWSTR, wintypes.LPCWSTR]
    return user32.FindWindowExW(h, None, "FIBSMasterLobby", None)


def lobby_text(h, control):
    user32.GetDlgItem.restype, user32.GetDlgItem.argtypes = wintypes.HWND, [wintypes.HWND, ctypes.c_int]
    buf = ctypes.create_unicode_buffer(200)
    user32.SendMessageW(user32.GetDlgItem(lobby_of(h), control), 0x000D, 200, buf)
    return buf.value


def lobby_shows(h, control):
    user32.GetDlgItem.restype, user32.GetDlgItem.argtypes = wintypes.HWND, [wintypes.HWND, ctypes.c_int]
    return bool(user32.IsWindowVisible(user32.GetDlgItem(lobby_of(h), control)))


def chat_visible(h):
    """Is the game chat of the main window showing?"""
    return bool(user32.IsWindowVisible(user32.GetDlgItem(h, 2001)))


class Result:
    stay = False
    pass


def chat_type(h, text, enter=True):
    """Types into the chat box beside the board."""
    box = user32.GetDlgItem(h, 2002)
    user32.SendMessageW(box, 0x000C, 0, ctypes.c_wchar_p(text))  # WM_SETTEXT
    if enter:
        user32.PostMessageW(box, WM_KEYDOWN, 0x0D, 0)
    time.sleep(0.6)


def chat_act(proc, h, res):
    def key(k):
        user32.PostMessageW(h, WM_KEYDOWN, ord(k), 0)
        time.sleep(0.6)
    chat_type(h, "hi Bob")
    chat_type(h, "only for Bob", enter=False)
    key("C")                       # public: the unsent line stays with Bob's chat
    user32.PostMessageW(user32.GetDlgItem(h, 2002), WM_KEYDOWN, 0x0D, 0)
    time.sleep(0.6)
    chat_type(h, "hi all")
    key("C")
    user32.PostMessageW(user32.GetDlgItem(h, 2002), WM_KEYDOWN, 0x0D, 0)
    time.sleep(0.6)


def chat_both_act(proc, h, res):
    """Both chats open: what is typed goes to the opponent, and to everyone only for the line after "To everyone..."."""
    def to_everyone():
        s = user32.GetDpiForWindow(h) / 96
        r = wintypes.RECT()
        user32.GetClientRect(h, ctypes.byref(r))
        user32.PostMessageW(h, 0x0201, 1, int(r.bottom - 59 * s) << 16 | int(r.right - 73 * s))
        user32.PostMessageW(h, 0x0202, 0, int(r.bottom - 59 * s) << 16 | int(r.right - 73 * s))
        time.sleep(0.6)
    res.srv.send("12 Bob good luck!", "13 Erin anyone up for a game?")
    time.sleep(0.5)
    chat_type(h, "one")
    to_everyone()
    chat_type(h, "two")
    chat_type(h, "three")
    to_everyone()
    to_everyone()                  # and back
    chat_type(h, "four")


def helpers(proc):
    """How many engine processes (FIBSMaster.exe --engine) this copy has started."""
    out = subprocess.run(["powershell", "-NoProfile", "-Command",
                          "@(Get-CimInstance Win32_Process -Filter 'ParentProcessId=%d' | Where-Object Name -like 'FIBSMaster*').ProcessId" % proc.pid],
                         capture_output=True, text=True, creationflags=0x08000000).stdout
    return [int(p) for p in out.split()]


def alive(pid):
    k = ctypes.windll.kernel32
    k.OpenProcess.restype = wintypes.HANDLE
    p = k.OpenProcess(0x100000, False, pid)
    if not p:
        return False
    running = k.WaitForSingleObject(wintypes.HANDLE(p), 0) == 0x102
    k.CloseHandle(wintypes.HANDLE(p))
    return running


def shown(h, res):
    """What the program shows now: the rolls on the board, the suggestion's text and its arrows."""
    f = os.path.join(res.dir, "rolls.txt")
    if os.path.exists(f):
        os.remove(f)
    user32.PostMessageW(h, WM_APP_PICTURE, 0, 0)
    for _ in range(100):
        time.sleep(0.02)
        if os.path.exists(f) and os.path.getsize(f):
            break
    time.sleep(0.05)
    with open(f, encoding="utf-8") as t:
        lines = t.read().splitlines()
    return ([l for l in lines if l[:2] in ("0 ", "1 ")] + [l for l in lines if l.startswith("dice ")], next((l[5:] for l in lines if l.startswith("hint ")), ""),
            [tuple(int(v) for v in l.split()[1:]) for l in lines if l.startswith("arrow ")])


def press_button(h, res, label):
    """Clicks the button beside the board or on a page whose text starts like this. False: there is none."""
    f = os.path.join(res.dir, "buttons.txt")
    if os.path.exists(f):
        os.remove(f)
    user32.PostMessageW(h, WM_APP_PICTURE, 0, 0)
    time.sleep(1)
    s = user32.GetDpiForWindow(h) / 96
    with open(f, encoding="utf-8") as t:
        for line in t:
            v = line.rstrip("\n").split(" ", 6)
            if v[6].startswith(label):
                x, y = (float(v[1]) + float(v[3])) / 2 * s, (float(v[2]) + float(v[4])) / 2 * s
                user32.PostMessageW(h, 0x0201, 1, int(y) << 16 | int(x))
                time.sleep(0.5)
                return True
    return False


def rests_act(proc, h, res):
    """In the middle of a FIBS match: no suggestion there, on the local game or for the position page, and nothing to switch on."""
    res.seen = [shown(h, res)[1:]]
    user32.PostMessageW(h, WM_KEYDOWN, ord("H"), 0)
    time.sleep(1)
    res.seen.append(shown(h, res)[1:])
    res.offers = [b[2] for b in button_boxes(h, res) if "uggest" in b[2]]
    res.helpers = helpers(proc)
    user32.PostMessageW(h, WM_COMMAND, 706, 0)  # the local game
    time.sleep(3)
    res.seen.append(shown(h, res)[1:])
    res.offers += [b[2] for b in button_boxes(h, res) if "uggest" in b[2]]
    user32.PostMessageW(h, WM_KEYDOWN, ord("E"), 0)
    time.sleep(1)
    res.asked = press_button(h, res, "Best play") or press_button(h, res, "Double or")
    time.sleep(2)
    res.seen.append(shown(h, res)[1:])


def ai_rests_act(proc, h, res):
    """The computer's turn in the local game waits while a FIBS match is on."""
    user32.PostMessageW(h, WM_COMMAND, 706, 0)
    time.sleep(4)
    with open(os.path.join(res.dir, "autosave.txt")) as f:
        res.game = f.read()


def greet_act(proc, h, res):
    """The greeting waits in the box; Enter sends it."""
    buf = ctypes.create_unicode_buffer(200)
    user32.GetDlgItem.restype, user32.GetDlgItem.argtypes = wintypes.HWND, [wintypes.HWND, ctypes.c_int]
    box = user32.GetDlgItem(h, 2002)
    user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, ctypes.c_void_p]
    user32.SendMessageW(box, 0x000D, 200, ctypes.cast(buf, ctypes.c_void_p))
    res.box = buf.value
    if res.box:
        user32.PostMessageW(box, WM_KEYDOWN, 0x0D, 0)
        time.sleep(1)


def hints_act(proc, h, res, times=1200):  # (a busy PC needs its time; it ends as soon as the look is through)
    """Every suggestion from the moment the roll is there until 3-ply is done."""
    res.hints = []
    for _ in range(times):
        now = shown(h, res)[1:]
        if not res.hints or now != res.hints[-1]:
            res.hints.append(now)
        if "GNU 3-ply" in now[0] or "(GNU):" in now[0]:
            break
    res.hints = [n for n in res.hints if "GNU" in n[0]]  # (before the engine has loaded, a simpler one)


def begun_act(proc, h, res):
    """A move is begun as soon as the first suggestion shows, while 3-ply still thinks."""
    for _ in range(200):
        if "checking" in shown(h, res)[1]:
            break
    time.sleep(0.2)
    res.begun = []  # another window that opens just then can end a drag: then once more
    while len(res.begun) < 5 and not any(res.begun):
        drag(h, 15, (0.5, 0.5), 9)
        button_boxes(h, res)
        with open(os.path.join(res.dir, "buttons.txt"), encoding="utf-8") as f:
            res.begun.append(any(l.split(" ", 6)[5] == "1" and "Undo" in l for l in f))
    hints_act(proc, h, res)


def their_roll_act(proc, h, res):
    """The roll and the move come together, as from a bot; then a roll that can't be moved."""
    b = res.srv.board()
    res.srv.send("Bob rolls 5 and 3.", "Bob moves 12-17 17-20 .", board(START[0], {1: 2, 12: 4, 17: 3, 19: 5, 20: 1}))
    time.sleep(0.15)
    res.seen = [shown(h, res)[0]]
    time.sleep(1.2)
    res.seen.append(shown(h, res)[0])
    res.srv.send("Bob rolls 6 and 6.", "Bob can't move.", b)
    time.sleep(1.5)
    res.seen.append(shown(h, res)[0])
    user32.PostMessageW(h, WM_KEYDOWN, ord("R"), 0)
    time.sleep(1)
    res.seen.append(shown(h, res)[0])


def no_entry_act(proc, h, res):
    """As FIBS does it from the bar: our roll in words only, and a bot that rolls and moves at once; then the next one."""
    b = board(START[0], START[1], turn=-1)
    res.srv.send("You roll 6 and 5.", "", "You can't move.", "", b)
    time.sleep(0.4)
    res.seen = [shown(h, res)[0]]
    res.srv.send("Bob rolls 5 and 3.", "Bob moves 12-17 17-20 .", board(START[0], {1: 2, 12: 4, 17: 3, 19: 5, 20: 1}))
    time.sleep(1.5)
    res.seen.append(shown(h, res)[0])
    res.srv.send("You roll 4 and 4.", "", "You can't move.", "", b)
    time.sleep(0.4)
    res.seen.append(shown(h, res)[0])
    res.srv.send("Bob rolls 6 and 6.", "Bob can't move.", board(START[0], START[1]))
    time.sleep(1)
    res.seen.append(shown(h, res)[0])
    user32.PostMessageW(h, WM_KEYDOWN, ord("R"), 0)
    time.sleep(1)
    res.seen.append(shown(h, res)[0])


def arrows_say(text):
    """The moves a suggestion's text names, as (from, to)."""
    steps = [w.rstrip("*").split("/") for w in text.split(":", 1)[-1].split() if "/" in w]
    return [(25 if a == "bar" else int(a), 0 if b == "off" else int(b)) for a, b in steps]


def deep_act(proc, h, res):
    """GNU 3-ply suggestions: a second process works them out, and the window answers all the while."""
    res.helpers = helpers(proc)
    done = wintypes.DWORD()
    t = time.time()
    res.answers = bool(user32.SendMessageTimeoutW(h, 0, 0, 0, 2, 1000, ctypes.byref(done)))
    res.slow = time.time() - t


def right_click(h, fx, fy, times=1):
    """Right-clicks at a share of the window's width and height."""
    r = wintypes.RECT()
    user32.GetClientRect(h, ctypes.byref(r))
    for _ in range(times):
        user32.PostMessageW(h, 0x0204, 2, int(r.bottom * fy) << 16 | int(r.right * fx))
        time.sleep(0.12)


def bear_box_act(proc, h, res):
    """Ticks "Auto bear-off" beside the board, with the roll already waiting to be played."""
    press_button(h, res, "Auto bear-off")
    time.sleep(4)


def rclick_act(proc, h, res):
    right_click(h, 0.05, 0.1, 3)   # three quick clicks on our stack of five (point 13): one roll, no move
    time.sleep(2.5)
    user32.PostMessageW(h, WM_KEYDOWN, 0x0D, 0)  # Done: refused, as no checker has moved
    time.sleep(0.5)


def end_act(proc, h, res):
    """After the end: close the card, and try the keys of the answer. P, with nothing to reject, opens Progress: closed again."""
    for k in (0x1B, ord("A"), ord("P"), 0x1B):
        user32.PostMessageW(h, WM_KEYDOWN, k, 0)
        time.sleep(0.5)


def small_act(proc, h, res):
    user32.SetWindowPos(h, None, 0, 0, 980, 660, 0x16)  # the smallest it can be (moves nothing to the front)
    end_act(proc, h, res)


def overlaps(res):
    b = res.buttons
    return [(b[i][2], b[j][2]) for i in range(len(b)) for j in range(i)
            if min(b[i][1][2], b[j][1][2]) - max(b[i][1][0], b[j][1][0]) > 0.5 and min(b[i][1][3], b[j][1][3]) - max(b[i][1][1], b[j][1][1]) > 0.5]


def asleep_act(proc, h, res):
    """A resumed match whose opponent never rolls: leaving it is offered, and asks first."""
    press_button(h, res, "Leave match")
    time.sleep(0.5)
    res.unasked = [g for g in res.srv.got if g == "leave"]
    ask = window(proc.pid, "#32770")
    if ask:
        user32.PostMessageW(ask, WM_COMMAND, 6, 0)  # Yes
    time.sleep(1.5)


def silent_act(proc, h, res):
    """Is leaving offered by now, and does the text say who is waited for? Nothing is pressed."""
    res.offered = any(b[2].startswith("Leave match") for b in buttons_now(h, res))


def buttons_now(h, res):
    f = os.path.join(res.dir, "buttons.txt")
    if os.path.exists(f):
        os.remove(f)
    user32.PostMessageW(h, WM_APP_PICTURE, 0, 0)
    time.sleep(1)
    with open(f, encoding="utf-8") as t:
        return [(int(v[0]), [float(n) for n in v[1:5]], v[6]) for v in (line.rstrip("\n").split(" ", 6) for line in t)]


def again_act(proc, h, res):
    """The match-over card: its buttons, and one click on "Invite again"."""
    res.card = [b[2] for b in buttons_now(h, res) if 300 <= b[0] < 310]
    press_button(h, res, "Invite again")
    time.sleep(2)


def local_next_act(proc, h, res):
    """A local match: the first game is resigned; what happens then?"""
    user32.PostMessageW(h, WM_KEYDOWN, ord("L"), 0)  # closes the lobby
    time.sleep(1)
    user32.PostMessageW(h, WM_KEYDOWN, ord("R"), 0)
    time.sleep(1)
    user32.PostMessageW(h, WM_COMMAND, 201, 0)
    time.sleep(1)
    ask = window(proc.pid, "#32770")
    if ask:
        user32.PostMessageW(ask, WM_COMMAND, 6, 0)  # Yes
    time.sleep(1.5)
    res.over = any(b[2].startswith("Next game") for b in buttons_now(h, res))
    time.sleep(6)
    res.still = any(b[2].startswith("Next game") for b in buttons_now(h, res))


def rclick_done_act(proc, h, res):
    """Plays the roll with right-clicks: the click that plays the last checker must not confirm too."""
    right_click(h, 0.05, 0.1, 1)
    time.sleep(0.5)
    right_click(h, 0.644, 0.1, 2)
    time.sleep(1)
    res.early = [m for m in res.srv.got if m.startswith("move ")] if hasattr(res, "srv") else []
    right_click(h, 0.4, 0.5, 2)    # in the middle of the board
    time.sleep(2)


def rclick_confirm(how):
    """Plays 3-1 by dragging, clicking or right-clicking, then right-clicks at once (or as soon as it isn't a double click)."""
    def act(proc, h, res):
        if how == "right":
            right_click(h, 0.05, 0.1, 1)
            time.sleep(0.7)
            right_click(h, 0.644, 0.1, 1)
            time.sleep(0.3)
        elif how == "drag":
            drag(h, 8, 5)
            drag(h, 6, 5, wait=0)
        elif how == "both dice":
            drag(h, 24, 20, wait=0)
        else:
            for p in (8, 5, 6):
                drag(h, p)
            drag(h, 5, wait=0)
        right_click(h, 0.4, 0.5, 1)
        time.sleep(1.5)
    return act


def moves(r):
    return [g for g in r.alone + r.after if g.startswith("move ")]


def rclick_here_act(proc, h, res):
    """One right-click in the middle of the board, with a suggestion on it."""
    right_click(h, 0.4, 0.5)
    time.sleep(1.5)


def rclick_double_act(proc, h, res):
    right_click(h, 0.05, 0.1, 2)
    right_click(h, 0.40, 0.5, 2)
    time.sleep(1)


def watch_act(proc, h, res):
    """Watch Carol from the lobby, press every playing key, stop watching."""
    user32.PostMessageW(h, WM_KEYDOWN, ord("L"), 0)
    time.sleep(1.5)
    lobby = lobby_of(h)
    user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, ctypes.c_void_p]
    user32.GetDlgItem.restype, user32.GetDlgItem.argtypes = wintypes.HWND, [wintypes.HWND, ctypes.c_int]
    user32.SendMessageW(user32.GetDlgItem(lobby, 1015), 0x000C, 0, ctypes.cast(ctypes.c_wchar_p("watch Carol"), ctypes.c_void_p))
    user32.PostMessageW(lobby, WM_COMMAND, 1016, 0)
    time.sleep(2)
    for k in "RDTAPNHU\r ":
        user32.PostMessageW(h, WM_KEYDOWN, ord(k), 0)
        time.sleep(0.2)
    right_click(h, 0.3, 0.5)
    if not res.stay:
        user32.PostMessageW(h, WM_KEYDOWN, 0x1B, 0)
    time.sleep(1)


def box_text(h, text=None):
    """Types a line in the chat box and presses Enter; returns what is left in it."""
    box = user32.GetDlgItem(h, 2002)
    if text is not None:
        user32.SendMessageW(box, 0x000C, 0, ctypes.cast(ctypes.c_wchar_p(text), ctypes.c_void_p))
        user32.PostMessageW(box, WM_KEYDOWN, 0x0D, 0)
        time.sleep(0.5)
    b = ctypes.create_unicode_buffer(200)
    user32.SendMessageW(box, 0x000D, 200, ctypes.cast(b, ctypes.c_void_p))
    return b.value


def watch_to(h, i):
    """Clicks who reads the box: 0 all, 1 watchers, 2 and 3 one player."""
    s = user32.GetDpiForWindow(h) / 96
    r = wintypes.RECT()
    user32.GetClientRect(h, ctypes.byref(r))
    at = int((r.bottom / s - 10 - 58 - 28 - 15) * s) << 16 | int((r.right / s - 10 - 10 - 280 * (3.5 - i) / 4) * s)
    for m in (0x0201, 0x0202):
        user32.PostMessageW(h, m, 1, at)
    time.sleep(0.4)


def watch_chat_act(proc, h, res):
    res.stay = True
    watch_act(proc, h, res)
    res.left = []
    for i, text in enumerate(("hello all", "watchers only", "hi Carol", "hi Dave")):
        watch_to(h, i)
        res.left.append(box_text(h, text))
    user32.PostMessageW(h, WM_KEYDOWN, 0x1B, 0)
    time.sleep(1)
    box_text(h, "too late")  # the page is closed


def watch_stay_act(proc, h, res):
    res.stay = True
    watch_act(proc, h, res)


def drag(h, *stops, wait=0.4):
    """Drags a checker: each stop is a point of ours (25 bar, 0 off) or a share (x, y) of the board."""
    s = user32.GetDpiForWindow(h) / 96
    r = wintypes.RECT()
    user32.GetClientRect(h, ctypes.byref(r))
    W, H = r.right / s, r.bottom / s
    bw, bh = W - 300 - 30, H - 20  # the board beside the chat (App::layout)
    fw, fh = min(bw, bh * 1.55), min(bh, bw / 1.2)
    ox, oy, bw, bh = (bw - fw) / 2, (bh - fh) / 2, fw, fh
    col = (bw - 20) / 14.4

    def at(p):
        if isinstance(p, tuple):
            x, y = 10 + bw * p[0], 10 + bh * p[1]
        elif p == 0:
            x, y = 20 + 13.7 * col, 10 + bh * 0.8
        elif p == 25:
            x, y = 20 + 6.5 * col, 10 + bh * 0.4
        else:
            c = 12 - p if p <= 12 else p - 13
            x, y = 20 + (c + (1 if c >= 6 else 0) + 0.5) * col, 10 + bh * (0.9 if p <= 12 else 0.1)
        return int((y + oy) * s) << 16 | int((x + ox) * s)
    user32.PostMessageW(h, 0x0201, 1, at(stops[0]))
    for p in stops[1:]:
        user32.PostMessageW(h, 0x0200, 1, at(p))
        time.sleep(0.05)
    user32.PostMessageW(h, 0x0202, 0, at(stops[-1]))
    time.sleep(wait)


def drag_act(proc, h, res):
    drag(h, 8, (0.5, 0.5), 7)   # legal, then taken back
    user32.PostMessageW(h, WM_KEYDOWN, ord("U"), 0)
    time.sleep(0.3)
    drag(h, 13, (0.5, 0.5), 8)  # five points: not legal, it goes back
    drag(h, 8, (0.5, 0.5), 8)   # put back where it was
    drag(h, 8, (0.4, 0.5), 5)
    drag(h, 6)                  # clicks still work: the checker, then where it goes
    drag(h, 5)
    user32.PostMessageW(h, WM_KEYDOWN, 0x0D, 0)
    time.sleep(1)


def setup_act(proc, h, res):
    """Position setup in the middle of a match: it opens, but nothing reaches FIBS and the roll waits."""
    for k in ("E", "3", "1", "\r", "R", "D", "\x1b", "Q", "Q", "\x1b"):
        user32.PostMessageW(h, WM_KEYDOWN, ord(k), 0)
        time.sleep(0.4)


def logout_act(proc, h, res):
    lobby = lobby_of(h)
    user32.PostMessageW(lobby, 0x0111, 1005, 0)  # Log out
    time.sleep(4)


def pick(h, downs):
    """Selects a player in the lobby's list with the arrow keys."""
    user32.GetDlgItem.restype, user32.GetDlgItem.argtypes = wintypes.HWND, [wintypes.HWND, ctypes.c_int]
    lv = user32.GetDlgItem(lobby_of(h), 1008)
    for _ in range(downs):
        user32.PostMessageW(lv, WM_KEYDOWN, 0x28, 0)
        time.sleep(0.2)


def invite_act(proc, h, res):
    """Invite the first player, cancel, invite the second at once (FIBS wants a pause), then the first accepts late."""
    user32.PostMessageW(h, WM_KEYDOWN, ord("L"), 0)
    time.sleep(2.5)
    press = lambda b: (user32.PostMessageW(lobby_of(h), WM_COMMAND, b, 0), time.sleep(0.7))
    pick(h, 1)
    press(1031)  # 3 points
    res.label = lobby_text(h, 1010)
    press(1010)
    res.waiting = lobby_shows(h, 1024), lobby_text(h, 1024)
    press(1024)
    res.cancelled = lobby_shows(h, 1024), lobby_text(h, 1024)
    if res.stay:  # the first accepts all the same
        res.srv.send("** Player Erin has joined you for a 3 point match.", "Starting a new game with Erin.", res.srv.board().replace(":Bob:", ":Erin:"))
        time.sleep(2)
        return
    pick(h, 1)
    press(1010)
    res.queued = lobby_shows(h, 1024), lobby_text(h, 1024)
    time.sleep(7)
    press(1024)
    press(1024)  # OK
    res.closed = not lobby_shows(h, 1024)


def resume_act(proc, h, res):
    """Right-clicks the first player in the lobby, reads the menu and chooses its first line that can be chosen."""
    user32.PostMessageW(h, WM_KEYDOWN, ord("L"), 0)
    time.sleep(2.5)
    user32.GetDlgItem.restype, user32.GetDlgItem.argtypes = wintypes.HWND, [wintypes.HWND, ctypes.c_int]
    lv = user32.GetDlgItem(lobby_of(h), 1008)
    res.menus = []
    s = user32.GetDpiForWindow(h) / 96
    for row in range(2):
        at = int((36 + 26 * row) * s) << 16 | int(40 * s)
        user32.PostMessageW(lv, 0x0204, 2, at)
        user32.PostMessageW(lv, 0x0205, 0, at)
        time.sleep(0.7)
        box = window(proc.pid, "#32768")
        if not box:
            res.menus.append([])
            continue
        user32.SendMessageW.restype = ctypes.c_ssize_t
        menu = wintypes.HMENU(user32.SendMessageW(box, 0x01E1, 0, 0))
        lines = []
        for i in range(user32.GetMenuItemCount(menu)):
            b = ctypes.create_unicode_buffer(100)
            user32.GetMenuStringW(menu, i, b, 100, 0x400)
            lines.append((b.value, bool(user32.GetMenuState(menu, i, 0x400) & 3)))
        res.menus.append(lines)
        resume = len(lines) > 2 and lines[2][0].startswith("Resume")
        if resume:
            user32.SendMessageW(box, 0x01E5, 2, 0)  # MN_SELECTITEM
        for w in (box, lobby_of(h)):  # the menu's own loop reads the keys, whichever window they are for
            if window(proc.pid, "#32768"):
                user32.PostMessageW(w, WM_KEYDOWN, 0x0D if resume else 0x1B, 0)
                time.sleep(0.4)
        time.sleep(1)
    res.waiting = lobby_shows(h, 1024)


def invite_late_act(proc, h, res):
    res.stay = True
    invite_act(proc, h, res)


def toggle_act(proc, h, res):
    """L opens the lobby, a results page takes its room, Esc in the lobby closes it."""
    for k, name in (("L", "open"), ("S", "page"), ("\x1b", "back"), ("L", "shut")):
        user32.PostMessageW(h, WM_KEYDOWN, ord(k), 0)
        time.sleep(1)
        user32.PostMessageW(h, WM_APP_PICTURE, 0, 0)
        time.sleep(1)
        setattr(res, name, bool(user32.IsWindowVisible(lobby_of(h))))
    showing = lambda: bool(user32.IsWindowVisible(lobby_of(h)))
    s = user32.GetDpiForWindow(h) / 96
    r = wintypes.RECT()
    user32.GetClientRect(h, ctypes.byref(r))
    at = lambda x, y: int(y * s) << 16 | int(r.right + x * s)
    res.ways = []
    for way in ("button", "back", "menu", "back", "options"):  # hidden again each time, in the middle of a match
        if way == "button":  # Lobby, at the top right beside the board
            press_button(h, res, "Lobby")
        elif way == "back":  # Back to game
            user32.PostMessageW(lobby_of(h), WM_COMMAND, 1013, 0)
        else:
            if way == "options":
                user32.PostMessageW(h, WM_KEYDOWN, ord("O"), 0)
            user32.PostMessageW(h, WM_COMMAND, 701, 0)
        time.sleep(1)
        res.ways.append(showing())
    res.chat_with_lobby = chat_visible(h)
    # drag the panel's edge 80 to the left
    user32.PostMessageW(h, 0x0201, 1, at(-385, 300))
    for x in (-400, -430, -465):
        user32.PostMessageW(h, 0x0200, 1, at(x, 300))
        time.sleep(0.1)
    user32.PostMessageW(h, 0x0202, 0, at(-465, 300))
    time.sleep(0.5)


def panel_left_act(proc, h, res):
    """The side panel on the left: its lobby button, its edge, and the option that sends it back to the right."""
    s = user32.GetDpiForWindow(h) / 96
    at = lambda x, y: int(y * s) << 16 | int(x * s)
    res.sides = [next(b for b in button_boxes(h, res) if b[2].startswith("Roll"))[1][0]]
    res.pressed = [press_button(h, res, "Lobby")]
    time.sleep(0.5)
    r = wintypes.RECT()
    user32.GetWindowRect(lobby_of(h), ctypes.byref(r))
    p = wintypes.POINT(r.left, r.top)
    user32.ScreenToClient(h, ctypes.byref(p))
    res.lobby_at = p.x / s
    edge = 10 + (r.right - r.left) / s + 5
    user32.PostMessageW(h, 0x0201, 1, at(edge, 300))
    for x in (20, 50, 80):
        user32.PostMessageW(h, 0x0200, 1, at(edge + x, 300))
        time.sleep(0.1)
    user32.PostMessageW(h, 0x0202, 0, at(edge + 80, 300))
    time.sleep(0.5)
    user32.PostMessageW(lobby_of(h), WM_COMMAND, 1013, 0)
    time.sleep(0.5)
    user32.PostMessageW(h, WM_KEYDOWN, ord("O"), 0)
    time.sleep(0.5)
    res.pressed.append(press_button(h, res, "Right"))
    user32.PostMessageW(h, WM_KEYDOWN, 0x1B, 0)
    time.sleep(0.5)
    res.sides.append(next(b for b in button_boxes(h, res) if b[2].startswith("Roll"))[1][0])


def button_boxes(h, res):
    """Every button that shows now: id, box, label."""
    f = os.path.join(res.dir, "buttons.txt")
    if os.path.exists(f):
        os.remove(f)
    user32.PostMessageW(h, WM_APP_PICTURE, 0, 0)
    time.sleep(1)
    with open(f, encoding="utf-8") as t:
        rows = [l.rstrip("\n").split(" ", 6) for l in t]
    return [(int(v[0]), [float(n) for n in v[1:5]], v[6]) for v in rows]


def guide_act(proc, h, res):
    """The guide over a match on FIBS: every topic, no key reaches the match behind it, and Esc leads back to it."""
    before = len(res.srv.got)
    user32.PostMessageW(h, WM_KEYDOWN, 0x70, 0)
    time.sleep(1)
    res.topics = []
    for _ in range(12):
        boxes = button_boxes(h, res)
        res.topics.append(boxes)
        user32.PostMessageW(h, WM_KEYDOWN, 0x28, 0)
        time.sleep(0.3)
    for k in "RDTAPN":
        user32.PostMessageW(h, WM_KEYDOWN, ord(k), 0)
        time.sleep(0.2)
    res.guide_chat = chat_visible(h)
    time.sleep(1)
    res.guide_sent = [g for g in res.srv.got[before:] if g.split()[0] in GAME]
    user32.PostMessageW(h, WM_KEYDOWN, 0x1B, 0)
    time.sleep(0.5)
    res.guide_back = [b[2] for b in button_boxes(h, res)]


def run(label, script, settings="", pos=START, name="Bob", wait=6, keys="", picture_keys="", keywait=0, act=None, greeting=None, people=None, extra=None, env_more=None, client=None, marks=None, local=None, record=None):
    """One scenario: `wait` seconds with nobody at the keyboard, then `keys`. Returns what the client sent."""
    srv = Server(script, pos, name)
    srv.client = client or srv.client
    srv.start()
    data = tempfile.mkdtemp(prefix="fibsmaster-test-")
    d = os.path.join(data, "FIBSMaster")
    os.makedirs(d)
    with open(os.path.join(d, "settings.txt"), "w") as f:
        f.write("fibsmaster-settings 1\n" + settings)
    if local:
        with open(os.path.join(d, "autosave.txt"), "w") as f:
            f.write(local)
    for name, text in (record or {}).items():
        os.makedirs(os.path.join(d, "accounts", "tester", "matches"), exist_ok=True)
        with open(os.path.join(d, "accounts", "tester", "matches", name), "w", newline="\n") as f:
            f.write(text)
    if marks:
        with open(os.path.join(d, "marks.txt"), "w") as f:
            f.write(marks)
    if people:
        with open(os.path.join(d, "people.txt"), "w") as f:
            f.write(people)
    srv.extra = extra
    if greeting:
        with open(os.path.join(d, "greeting.txt"), "w") as f:
            f.write(greeting)
    env = dict(os.environ, APPDATA=data, FIBSMASTER_FIBS_HOST="127.0.0.1:%d" % srv.port,
               FIBSMASTER_TEST_AUTOCONNECT="1", FIBSMASTER_TEST_ACCOUNTS="tester",
               FIBSMASTER_TEST_RECONNECT_SEC="1", **(env_more or {}))
    proc = subprocess.Popen([EXE], env=env)
    res = Result()
    res.srv, res.dir = srv, d
    try:
        res.ready = srv.ready.wait(20)
        time.sleep(wait)
        res.alone = list(srv.got)
        h = window(proc.pid)
        res.alive = proc.poll() is None and h is not None
        for k in keys:
            user32.PostMessageW(h, WM_KEYDOWN, ord(k), 0)
            time.sleep(1.2)
        if act:
            act(proc, h, res)
        time.sleep(keywait)
        res.chat = chat_visible(h)
        lobby = lobby_of(h)
        res.lobby = lobby is not None and bool(user32.IsWindowVisible(lobby))
        user32.PostMessageW(h, WM_APP_PICTURE, 0, 0)  # draws the page that is open: a window behind the others may not
        time.sleep(1)
        res.buttons = []
        if os.path.exists(os.path.join(d, "buttons.txt")):
            with open(os.path.join(d, "buttons.txt"), encoding="utf-8") as f:
                for line in f:
                    v = line.rstrip("\n").split(" ", 6)
                    res.buttons.append((int(v[0]), [float(n) for n in v[1:5]], v[6]))
        res.alive = res.alive and proc.poll() is None
        if KEEP and h:
            for i, k in enumerate(" " + picture_keys):
                if k != " ":
                    user32.PostMessageW(h, WM_KEYDOWN, ord(k), 0)
                time.sleep(0.5)
                pic = os.path.join(d, "picture.bmp")
                user32.PostMessageW(h, WM_APP_PICTURE, 0, 0)
                for _ in range(50):  # up to 5 s: a busy PC draws slowly
                    time.sleep(0.1)
                    if os.path.exists(pic):
                        break
                time.sleep(0.5)
                if os.path.exists(pic):
                    shutil.move(pic, os.path.join(KEEP, "%s-%d.bmp" % (label, i)))
                else:
                    print("  note: no picture of", label)
        time.sleep(0.3)
        res.after = srv.got[len(res.alone):]
        res.files = {}
        for base, _, names in os.walk(d):
            for n in names:
                if n.endswith((".txt", ".review")):
                    with open(os.path.join(base, n), encoding="utf-8", errors="replace") as f:
                        key = "log" if n.startswith("session-") else n
                        res.files[key] = f.read()
    finally:
        proc.terminate()
        proc.wait(10)
        shutil.rmtree(data, ignore_errors=True)
    res.login = next((g for g in srv.got if g.startswith("login")), "")
    res.acted = [g for g in res.alone if g.split()[0] in GAME]
    return res


ERIN = ["5 Erin - - 1 0 1900.00 300 0 1700000000 host x -", "6"]
GAPS = ({6: 1, 5: 3}, {24: 15}, 11, (2, 1))  # no die takes a checker off
HALF = ({6: 2, 3: 1}, {24: 15}, 12, (4, 3))  # one die does, the other doesn't
GAMMON = ({12: 5, 6: 10}, {24: 3}, 0, (3, 1))  # a race that can be lost as a gammon
OUTSIDE = ({9: 1, 8: 1, 6: 1, 4: 1}, {24: 15}, 11, (3, 1))  # a race, two not home
RACE = ({6: 2, 3: 2}, {24: 15}, 11, (6, 3))  # all home, no contact, both dice bear off: 6/off 3/off


def board_text(me, opp, off):
    """The board as the program writes it: both sides in their own numbering, 0 off, 25 the bar."""
    w, b = [0] * 26, [0] * 26
    for p, n in me.items():
        w[p] = n
    for p, n in opp.items():
        b[25 - p] = n
    w[0], b[0] = off, 15 - sum(opp.values())
    return " ".join(str(v) for v in w + b)


# a match with Bob that was left after two moves, and one he lost by dropping
RECORD = """FIBSMASTER-RECORD 1
time 1796000000
length 3
white tester
black Bob
source fibs
suggestions off

3-point match
Game 1
Opening roll: White 3, Black 1; White starts
White 3-1: 8/5 6/5
Black 6-4: 24/18 18/14
White 5-2: 13/8 13/11
"""
RECORD_OVER = RECORD.replace("1796000000", "1796086400").replace("3-point", "1-point").replace("length 3", "length 1") + "Black resigns\nWhite wins 1 point(s)  Score: White 1, Black 0\nWhite wins the match\n"


def local_game(pos, turn=0, phase=3):
    """autosave.txt: a game against the computer, or two people, with a roll to play."""
    me, opp, off, dice = pos
    return "FIBSMASTER-MATCH 1\n7 0 0 0 0 1 -1 %d 1 %d 6 1\n%s\n%s\n-1 0 1 0 0\n0\n" % (turn, phase, board_text(me, opp, off), "%d %d 0" % dice if phase == 3 else "0 0 0")


# 6-5: the 6 can be played, the 5 can't, before it or after
ONE_DIE = ({24: 1, 1: 2}, {19: 2, 13: 2, 12: 2, 7: 2}, 12, (6, 5))
# 6-1: 2-ply plays 15/9/8, 3-ply clearly prefers 8/2 6/5
CHANGES = ({5: 1, 6: 4, 8: 5, 13: 4, 15: 1}, {24: 1, 20: 3, 19: 3, 18: 3, 17: 2, 16: 1, 7: 2}, 0, (6, 1))
ENDS = ("end_off", "end_resign", "end_drop", "end_lost", "end_quit", "end_game", "end_line")


def main():
    on = "hint=1\nanalysis_plies=3\n"  # everything an engine could be asked by
    old = "forced_moves=1\nroll_when_no_double=1\nfibs_auto_bearoff=1\nhint=1\n"
    jobs = {
        "forced": dict(script="move", pos=FORCED, settings=old),
        "forced_off": dict(script="move", pos=FORCED, settings="forced_moves=0\n"),
        "chat": dict(script="chat", act=chat_act),
        "chat_both": dict(script="chat", settings="chat_view=2\n", act=chat_both_act),
        "deep": dict(script="offline", local=local_game(START), settings="hint=1\nanalysis_plies=3\n", wait=9, act=deep_act),
        "hint_same": dict(script="offline", local=local_game(START), settings="hint=1\nanalysis_plies=3\n", wait=4, act=hints_act),
        "hint_change": dict(script="offline", local=local_game(CHANGES), settings="hint=1\nanalysis_plies=3\n", wait=4, act=hints_act),
        "hint_begun": dict(script="offline", local=local_game(CHANGES), settings="hint=1\nanalysis_plies=3\n", wait=1, act=begun_act),
        "no_entry": dict(script="turn", settings="speed=0\n", act=no_entry_act),
        "their_roll": dict(script="turn", settings="speed=0\n", act=their_roll_act),
        "on_sug": dict(script="move", settings=on, act=rclick_here_act),
        "on_sug_waits": dict(script="move", settings=on, name="MonteCarlo", client="-", wait=9, act=rclick_here_act),
        "on_sug_invited": dict(script="invite", settings=on, name="MonteCarlo", client="-", wait=9),
        "on_rests": dict(script="move", local=local_game(START), settings=on + "tutor=1\n", wait=9, act=rests_act),
        "on_ai_rests": dict(script="turn", local=local_game(START, turn=1), settings=on + "mode=1\n", act=ai_rests_act),
        "ai_plays": dict(script="offline", local=local_game(START, turn=1), settings="mode=1\n", act=ai_rests_act),
        "deep_off": dict(script="offline", local=local_game(START), settings="analysis_plies=3\n", wait=9, act=deep_act),
        "left_match": dict(script="offline", record={"20261201-120000-Bob.txt": RECORD}, keys="Q", keywait=8),
        "left_then_over": dict(script="offline", record={"20261201-120000-Bob.txt": RECORD, "20261202-120000-Bob.txt": RECORD_OVER}, keys="Q", keywait=8),
        "taken": dict(script="taken", keys="D", keywait=7),
        "taken_off": dict(script="taken", settings="roll_when_no_double=0\n", keys="D", keywait=7),
        "drop": dict(script="drop", wait=9),
        "bear_box": dict(script="move", pos=RACE, settings="fibs_auto_bearoff=0\n", act=bear_box_act),
        "rclick": dict(script="turn", act=rclick_act),
        "guide": dict(script="turn", act=guide_act),
        "asleep": dict(script="asleep", env_more={"FIBSMASTER_TEST_WAIT_SEC": "3"}, wait=8, act=asleep_act),
        "asleep_soon": dict(script="asleep"),
        "silent_bot": dict(script="asleep", name="MonteCarlo", wait=8, act=silent_act),
        "silent_person": dict(script="asleep", wait=14, act=silent_act),
        "again": dict(script="end_off", act=again_act),
        "again_quiet": dict(script="end_lost", settings="speed=2\ncelebrate=0\n"),
        "again_party": dict(script="end_off", settings="speed=1\n", wait=2, act=again_act),
        "local_next": dict(script="watch", settings="fibs_auto_next_game=1\n", act=local_next_act),
        "local_ask": dict(script="watch", act=local_next_act),
        "rclick_done": dict(script="move", act=rclick_done_act),
        **{k: dict(script=k, act=end_act) for k in ENDS},
        **{k + "_small": dict(script=k, act=small_act) for k in ENDS},
        "double_small": dict(script="double", act=lambda p, h, r: (user32.SetWindowPos(h, None, 0, 0, 980, 660, 0x16), time.sleep(1))),
        **{"confirm " + k: dict(script="move", settings="speed=1\nroll_when_no_double=1\n", act=rclick_confirm(k)) for k in ("right", "drag", "click", "both dice")},
        "confirm one die": dict(script="move", settings="forced_moves=0\n", pos=ONE_DIE, act=lambda p, h, r: (drag(h, 24), drag(h, 18, wait=0), right_click(h, 0.4, 0.5, 1), time.sleep(1.5))),
        "rclick_double": dict(script="double", act=rclick_double_act),
        "greet": dict(script="turn", settings="greeting=1\nboard=8\n", greeting="Hi, good luck!\rresign n\nleave\n", act=greet_act),
        "greet_off": dict(script="turn", settings="board=7\n", greeting="Hi\n", act=greet_act),
        "greet_resume": dict(script="resume", settings="greeting=1\nboard=6\n", greeting="Hi\n", act=greet_act),
        "drop_off": dict(script="drop", settings="fibs_reconnect=0\n"),
        "logout": dict(script="turn", act=logout_act),
        "bot": dict(script="move", name="GammonBot_IV", settings=old),
        "turn": dict(script="turn", settings=old, keys="R"),
        "old_key": dict(script="turn", keys="BR"),
        "page": dict(script="turn", keys="PRD"),
        "double": dict(script="double", settings=old, keys="A"),
        "resign": dict(script="resign", keys="P"),
        "join": dict(script="join", keys="N"),
        "invite": dict(script="invite"),
        "lobby": dict(script="turn", keys="L"),
        "panel_left": dict(script="turn", settings="panel_left=1\n", act=panel_left_act),
        "bear_box_left": dict(script="move", pos=RACE, settings="panel_left=1\nfibs_auto_bearoff=0\n", act=bear_box_act),
        "lobby_keys": dict(script="turn", act=toggle_act),
        "resume_menu": dict(script="watch", act=resume_act, extra=ERIN),
        "invite_cancel": dict(script="watch", act=invite_act, extra=ERIN),
        "invite_late": dict(script="watch", act=invite_late_act, extra=ERIN),
        "next_game": dict(script="join", settings="fibs_auto_next_game=1\n", wait=9),
        "next_game_over": dict(script="won", settings="fibs_auto_next_game=1\n", wait=9),
        "silent": dict(script="silent", settings="roll_when_no_double=0\n", wait=9, keys="R"),
        "silent_on": dict(script="silent", wait=9),
        "on_move": dict(script="move", settings=on, pos=FORCED),
        "on_turn": dict(script="turn", settings=on),
        "on_double": dict(script="double", settings=on),
        "bearoff": dict(script="move", pos=RACE, settings=old),
        "bearoff_off": dict(script="move", pos=RACE, settings="fibs_auto_bearoff=0\n"),
        **{"bear_%s_%s" % (n, s): dict(script="move", pos=p, settings="fibs_auto_bearoff=1\nbearoff_from_race=1\nbearoff_style=%d\n" % s + (on if s == 3 else ""))
           for n, p in (("none", GAPS), ("half", HALF), ("race", OUTSIDE), ("contact", START)) for s in (1, 3)},
        "on_bear": dict(script="move", pos=RACE, settings=on),
        "race_roll": dict(script="turn", pos=OUTSIDE, settings="bearoff_from_race=1\nroll_in_bearoff=1\n"),
        "race_off": dict(script="move", pos=OUTSIDE, settings="bearoff_from_race=0\n"),
        "race_off_roll": dict(script="turn", pos=OUTSIDE, settings="bearoff_from_race=0\nroll_in_bearoff=1\n"),
        "race_gammon": dict(script="move", pos=GAMMON, settings="bearoff_from_race=1\n"),
        "race_gammon_roll": dict(script="turn", pos=GAMMON, settings="bearoff_from_race=1\nroll_in_bearoff=1\n"),
        "bear_roll": dict(script="turn", pos=RACE, settings="fibs_auto_bearoff=1\nroll_in_bearoff=1\n"),
        "bear_roll_off": dict(script="turn", pos=RACE, settings="fibs_auto_bearoff=0\nroll_in_bearoff=1\n"),
        "bear_roll_contact": dict(script="turn", settings="fibs_auto_bearoff=1\nroll_in_bearoff=1\n"),
        "bear_roll_double": dict(script="double", pos=RACE, settings="fibs_auto_bearoff=1\nroll_in_bearoff=1\n"),
        "bearoff_on_turn": dict(script="turn", pos=RACE, keys="R", keywait=5),
        "contact": dict(script="move", pos=({6: 3, 5: 2}, {1: 1, 24: 14}, 10, (2, 1))),
        "watch": dict(script="watch", act=watch_act),
        "watch_chat": dict(script="watch", settings="greeting=1\n", greeting="Hi there", name="Eve", act=watch_chat_act),
        "watch_over": dict(script="watch", act=lambda p, h, r: (setattr(r, "stay", True), watch_act(p, h, r), setattr(r, "rolls", shown(h, r)[0]), setattr(r, "left", box_text(h, "still there?")))),
        "on_watch": dict(script="watch", settings=on, name="Eve", act=watch_stay_act),
        "drag": dict(script="move", settings="speed=2\n", act=drag_act),
        "drag_two_dice": dict(script="move", settings="speed=2\n", act=lambda p, h, r: (drag(h, 24, (0.3, 0.3), 20), user32.PostMessageW(h, WM_KEYDOWN, 0x0D, 0), time.sleep(1))),
        "setup": dict(script="turn", act=setup_act),
        "sound_off": dict(script="move", settings="sounds=0\n"),
        "blocked": dict(script="invite", people="Bob\tblocked\t\n"),
        "friend": dict(script="invite", people="Bob\tfriend\tslow but kind\n", keys="L"),
        "won": dict(script="won", keys="P"),
        "on_won": dict(script="won", settings=on, keys="P"),
    }
    if os.environ.get("FIBSMASTER_TEST_ONLY"):  # part of the names, for a quick look: no checks, only what was sent
        jobs = {k: v for k, v in jobs.items() if any(w in k for w in os.environ["FIBSMASTER_TEST_ONLY"].split(","))}
        with concurrent.futures.ThreadPoolExecutor(7) as ex:
            for k, r in zip(jobs, ex.map(lambda kv: run(kv[0], **kv[1]), jobs.items())):
                print(k, "| alone:", r.acted, "| after:", [g for g in r.after if g.split()[0] in GAME], "|", len(r.buttons), "buttons", {a: v for a, v in vars(r).items() if a in ("offered", "card", "over", "still", "hints", "pressed", "answers")}, overlaps(r))
        return 0
    with concurrent.futures.ThreadPoolExecutor(7) as ex:  # seven windows at a time: gentle on the PC
        got = dict(zip(jobs, ex.map(lambda kv: run(kv[0], **kv[1]), jobs.items())))
    dice = got["bot"].files.get("fibs_dice_stats.txt", "").splitlines()
    sounds = lambda k: got[k].files.get("sounds.txt", "").split("\n")[:-1]
    checks = [("every scenario reached its position and the program kept running",
               all(r.ready and r.alive for r in got.values())),
              ("board style 3 requested", "set boardstyle 3" in got["bot"].alone),
              ("the board is asked for after the roll", got["bot"].alone.count("board") >= 2)]
    checks += [("never acts by itself: " + k, r.acted == []) for k, r in got.items() if k not in ("bearoff", "on_bear", "bear_none_1", "bear_none_3", "bear_half_1", "bear_half_3", "bear_race_1", "bear_race_3", "race_roll", "bear_roll", "forced", "on_move", "silent_on")]
    history = lambda k: [h for h in got[k].files.get("history.txt", "").splitlines() if h.startswith("m ")]
    checks += [
        ("a match by hand is recorded as by hand", len(history("won")) == 1 and history("won")[0].split()[2:5] == ["1", "7", "0"]),
        ("... whatever the options say", len(history("on_won")) == 1 and history("on_won")[0].split()[2:5] == ["1", "7", "0"]),
        ("the opponent's rating is noted when a match starts", " Bob 1600.00 " in got["turn"].files.get("history.txt", "")),
        ("our record against the opponent is kept", "\nBob 0 1 0 1 0 7 0" in got["won"].files.get("fibs_record.txt", "")),
        ("every login gives the same name", all(r.login.startswith("login FIBSMaster_V1 1008 tester ") for r in got.values())),
        ("no suggestion during a FIBS match: not there, not in the local game, not for a position set up; and no engine process runs",
         all(t in ("", None) and not a for t, a in got["on_rests"].seen) and not got["on_rests"].offers and not got["on_rests"].helpers),
        ("the computer opponent rests during a FIBS match, and plays without one", got["on_ai_rests"].game.split("\n")[1].split()[7:10] == ["1", "1", "3"] and
         got["ai_plays"].game.split("\n")[1].split()[7:10] != ["1", "1", "3"]),
        ("a FIBS match that can still be resumed is not reviewed; once a later one with that player is over it is",
         not [f for f in got["left_match"].files if f.endswith(".review")] and len([f for f in got["left_then_over"].files if f.endswith(".review")]) == 2),
        ("auto bear-off: plays the fixed rule, once, and does nothing else", got["bearoff"].acted == ["move 6-off 3-off"]),
        ("auto bear-off waits for our roll", [g for g in got["bearoff_on_turn"].after if g.split()[0] in GAME] == ["roll", "move 6-off 3-off"]),
        ("a forced move is played, once", all(len(got[k].acted) == 1 and got[k].acted[0].startswith("move ") for k in ("forced", "on_move"))),
        ("auto-roll after our double is taken, once", [g for g in got["taken"].after if g.split()[0] in GAME] == ["double", "roll"]),
        ("auto-roll off: waits for R", [g for g in got["taken_off"].after if g.split()[0] in GAME] == ["double"]),
        ("auto-roll when FIBS waits and we can't double, once", got["silent_on"].acted == ["roll"]),
        ("match chat and public chat stay apart", [g for g in got["chat"].after if g.startswith(("say", "shout"))] ==
         ["say hi Bob", "shout hi all", "say only for Bob"]),
        ("with both chats open, a line goes to the opponent unless sent to everyone", [g for g in got["chat_both"].after if g.startswith(("say", "shout"))] ==
         ["say one", "shout two", "say three", "say four"]),
        ("suggestions are worked out by processes of their own (2-ply and 3-ply), which end with the program",
         len(got["deep"].helpers) == 2 and got["deep"].answers and not any(alive(p) for p in got["deep"].helpers)),
        ("the arrows are the suggestion's text, always", all(arrows_say(t) == a for k in ("hint_same", "hint_change", "hint_begun") for t, a in got[k].hints)),
        ("one steady suggestion: the arrows stay when 3-ply agrees", len({tuple(a) for t, a in got["hint_same"].hints}) == 1 and got["hint_same"].hints[-1][0].startswith("Suggestion (GNU 3-ply):")),
        ("a clearly better play replaces it once, and says so", [t.split(":")[0] for t, a in got["hint_change"].hints][-1] == "Suggestion (GNU 3-ply, updated)" and sorted(got["hint_change"].hints[-1][1]) == [(6, 5), (8, 2)]),
        ("a suggestion never changes under a move already begun", any(got["hint_begun"].begun) and len({tuple(a) for t, a in got["hint_begun"].hints}) == 1 and "checking" not in got["hint_begun"].hints[-1][0]),
        ("the opponent's roll shows before the checkers move, stays until we roll, and shows when they can't move",
         got["their_roll"].seen == [["1 53 1 0 1", "dice 53 1"], ["1 53 0 0 0", "dice 53 1"], ["1 66 0 1 0", "dice 66 1"], ["dice 31 0"]]),
        ("a roll of ours that can't be moved shows, beside the opponent's next one, until we roll again",
         [[" ".join(l.split()[i] for i in (0, 1, 3)) for l in s[:-1]] for s in got["no_entry"].seen] == [["0 65 1"], ["0 65 1", "1 53 0"], ["0 44 1"], ["0 44 1", "1 66 1"], []]),
        ("watching: the latest roll shows", got["watch_over"].rolls[-1] == "dice 66 1"),
        ("a suggestion is never played for the player: not by a right-click and not by itself",
         not any(got[k].acted or moves(got[k]) or [g for g in got[k].after if g.split()[0] in GAME] for k in ("on_sug", "on_sug_waits", "on_sug_invited"))),
        ("no suggestions, no 3-ply; and none of it plays a move", not got["deep_off"].helpers and not [g for k in ("deep", "deep_off", "hint_same") for g in got[k].alone + got[k].after if g.startswith("move ")]),
        ("a dropped connection is made again, and nobody is invited or joined",
         len([g for g in got["drop"].alone if g.startswith("login")]) == 3 and not [g for g in got["drop"].alone if g.split()[0] in ("join", "invite", "resume")]),
        ("the greeting waits in the chat box of a new match, as one line, and only Enter sends it",
         got["greet"].box == "Hi, good luck! resign n" and [g for g in got["greet"].after if g.startswith(("say", "kibitz", "resign", "leave"))] == ["say Hi, good luck! resign n"] and
         not [g for r in got.values() for g in r.alone if g.startswith(("kibitz", "say", "tell", "shout"))] and not got["greet_off"].box and not got["greet_resume"].box),
        ("on FIBS every roll of the bear-off is played by the fixed rule, whatever style is chosen", got["on_bear"].acted == ["move 6-off 3-off"] and
         all(got["bear_none_%d" % s].acted == ["move 5-3 5-4"] and got["bear_half_%d" % s].acted == ["move 6-2 3-off"] for s in (1, 3))),
        ("with At the race it brings the checkers home too, and Auto-roll during bear-off rolls there", all(got["bear_race_%d" % s].acted == ["move 9-6 6-5"] for s in (1, 3)) and
         got["race_roll"].acted == ["roll", "move 9-6 6-5"]),
        ("... but nothing before that without it, while a gammon could be lost, or with contact",
         not any(got[k].acted for k in ("race_off", "race_off_roll", "race_gammon", "race_gammon_roll", "bear_contact_1", "bear_contact_3"))),
        ("auto-roll during bear-off rolls once, then bears off", got["bear_roll"].acted == ["roll", "move 6-off 3-off"]),
        ("ticking the box beside the board bears off at once", [g for g in got["bear_box"].after if g.split()[0] in GAME] == ["move 6-off 3-off"] and
         "fibs_auto_bearoff=1" in got["bear_box"].files.get("settings.txt", "")),
        ("a right-click on the board rolls, once, and moves nothing", [g for g in got["rclick"].after if g.split()[0] in GAME] == ["roll"]),
        ("right-clicks play a roll, and one more confirms it, once", len([g for g in got["rclick_done"].after if g.startswith("move ")]) == 1 and not got["rclick_done"].early and
         not [g for g in got["rclick_done"].after if g == "roll"]),
        ("Accept and Reject go when the offer is answered or the match ends, and their keys do nothing",
         all(not [g for g in got[k].after if g in ("accept", "reject")] and not [b for b in got[k].buttons if b[2].startswith(("Accept", "Reject"))]
             for e in ENDS if e != "end_line" for k in (e, e + "_small"))),
        ("after a match there is one button beside the board: back to the lobby",
         all([b[2] for b in got[k].buttons if b[0] < 30] == ["Return to lobby (L)"] for k in ("end_off", "end_resign", "end_drop", "end_lost", "end_quit"))),
        ("the guide opens over a match with all its topics", len(got["guide"].topics) == 12 and all(len(t) == 13 for t in got["guide"].topics)),
        ("no key reaches the match behind the guide, and the chat is out of its way", got["guide"].guide_sent == [] and not got["guide"].guide_chat),
        ("Esc closes the guide, and the match is there again", any(b.startswith("Roll") for b in got["guide"].guide_back)),
        ("no two buttons overlap, in any of these scenarios", all(r.buttons and not overlaps(r) for r in got.values())),
        ("an opponent who never rolls: leaving is offered after a while, asks first, and is sent once",
         [g for g in got["asleep"].after if g in ("leave", "resign n", "bye")] == ["leave"] and not got["asleep"].unasked and [b[2] for b in got["asleep"].buttons if b[0] < 30] == ["Return to lobby (L)"]),
        ("... and not at once, or by itself", not [g for k in got if k != "asleep" for g in got[k].after + got[k].alone if g == "leave"] and not [b for b in got["asleep_soon"].buttons if b[0] < 30]),
        ("a silent bot after launch: leaving is offered within seconds, but not yet for a person", got["silent_bot"].offered and not got["silent_person"].offered),
        ("the match-over card invites the same player again, on a click only, once and for the same length",
         all("Invite again (N)" in got[k].card and [g for g in got[k].after if g.startswith("invite")] == ["invite Bob 7"] and not [g for g in got[k].alone if g.startswith("invite")] for k in ("again", "again_party")) and
         not [g for k in ENDS for g in got[k].alone + got[k].after if g.startswith("invite")]),
        ("a won or lost match sounds once, with the animation off too", sounds("again").count("win") == 1 and sounds("again_quiet").count("loss") == 1 and sounds("again_party").count("win") == 1),
        ("a local match goes on by itself with the option on, and asks with it off", got["local_next"].over and not got["local_next"].still and got["local_ask"].over and got["local_ask"].still),
        ("a right-click confirms at once, however the move was made", all([g for g in got[k].after if g.startswith("move ")] == [m] for k, m in (
            ("confirm right", "move 13-10 24-23"), ("confirm drag", "move 8-5 6-5"), ("confirm click", "move 8-5 6-5"), ("confirm both dice", "move 24-21 21-20"), ("confirm one die", "move 24-18")))),
        ("a right-click never answers a double", not [g for g in got["rclick_double"].after if g.split()[0] in GAME]),
        ("reconnect off: stays away", len([g for g in got["drop_off"].alone + got["drop_off"].after if g.startswith("login")]) == 1),
        ("after Disconnect nothing logs in again", not [g for g in got["logout"].after if g.startswith("login")] and "bye" in got["logout"].after),
        ("R rolls, once", [g for g in got["turn"].after if g in GAME] == ["roll"]),
        ("R and D do nothing while a results page is open", not [g for g in got["page"].after if g in GAME]),
        ("key B opens nothing any more", "roll" in got["old_key"].after),
        ("the chat shows beside the board, not over the results pages", got["turn"].chat and not got["page"].chat),
        ("L opens the FIBS lobby", got["lobby"].lobby and not got["turn"].lobby),
        ("the lobby gives way to a page, comes back, and L closes it", (got["lobby_keys"].open, got["lobby_keys"].page, got["lobby_keys"].back, got["lobby_keys"].shut) ==
         (True, False, True, False)),
        ("the lobby comes back by its button, the menu and from another page, during a match", got["lobby_keys"].ways == [True, False, True, False, True] and
         not got["lobby_keys"].chat_with_lobby),
        ("the side panel can stand on the left: its buttons, lobby and edge work there, and the option moves it back", got["panel_left"].pressed == [True, True] and got["panel_left"].sides[0] < 200 < got["panel_left"].sides[1] and
         abs(got["panel_left"].lobby_at - 10) < 1.5 and any("lobby_width=%d" % w in got["panel_left"].files.get("settings.txt", "") for w in range(448, 453)) and "panel_left=0" in got["panel_left"].files.get("settings.txt", "") and
         "fibs_auto_bearoff=1" in got["bear_box_left"].files.get("settings.txt", "")),
        ("the panel's edge can be dragged and its width is kept", "lobby_width=45" in got["lobby_keys"].files.get("settings.txt", "") or
         "lobby_width=44" in got["lobby_keys"].files.get("settings.txt", "")),
        ("the lobby closes when a match starts", not got["invite_late"].lobby),
        ("a right-click in the lobby offers to resume a saved match, with its length and score, and only that one", got["resume_menu"].menus[0][2] == ("Resume match to 5 (you 2, they 1)", False)
         and not any("Resume" in t for t, _ in got["resume_menu"].menus[1]) and [g for g in got["resume_menu"].after if g.startswith("invite")] == ["invite Erin"] and got["resume_menu"].waiting),
        ("an invitation is sent once, waits with Cancel, and cancelling sends nothing", got["invite_cancel"].label == "Invite Erin" and
         got["invite_cancel"].waiting == (True, "Cancel") and got["invite_cancel"].cancelled == (True, "OK") and
         [g for g in got["invite_late"].after if g.split()[0] in GAME] == ["invite Erin 3"]),
        ("an invitation FIBS makes wait is sent again, until it is accepted by FIBS", got["invite_cancel"].queued == (True, "Cancel") and got["invite_cancel"].closed and
         [g for g in got["invite_cancel"].after if g.split()[0] in GAME][0] == "invite Erin 3" and
         set(g for g in got["invite_cancel"].after[1:] if g.split()[0] in GAME) == {"invite Bob 3"}),
        ("on FIBS the next game waits for the player, whatever the option says", not got["next_game"].acted and not got["next_game_over"].acted),
        ("A accepts the double", "accept" in got["double"].after),
        ("P rejects the resignation", "reject" in got["resign"].after),
        ("N joins the next game", "join" in got["join"].after),
        ("no prompt from FIBS: the Roll button is offered", [g for g in got["silent"].after if g in GAME] == ["roll"]),
        ("dice recorded: ours and the opponent's, not a watched game's",
         len(dice) > 3 and dice[1].split()[:6] == ["1", "0", "1", "0", "0", "0"] and dice[2].split()[:6] == ["0", "1", "0", "0", "0", "1"]),
        ("watching: asks for the board, plays nothing, and stops", got["watch"].after == ["watch Carol", "board", "unwatch"]),
        ("watching: each line goes to those it says, no greeting is sent, nothing after the watching", got["watch_chat"].after ==
         ["watch Carol", "board", "kibitz hello all", "whisper watchers only", "tell Carol hi Carol", "tell Dave hi Dave", "unwatch"]
         and got["watch_chat"].left == [""] * 4),
        ("watching: once their match is over nothing is sent, and the text stays", got["watch_over"].after == ["watch Carol", "board"]
         and got["watch_over"].left == "still there?"),
        ("watching with suggestions on plays nothing either", got["on_watch"].after == ["watch Carol", "board"]),
        ("a watched match never counts as ours", not history("watch") and not got["watch"].files.get("fibs_record.txt", "").count("Dave")
         and not any("Dave" in k for k in got["watch"].files)),
        ("checkers can be dragged; a wrong drop goes back; clicks still work", [g for g in got["drag"].after if g.split()[0] in GAME] == ["move 8-5 6-5"]),
        ("position setup and the quiz send nothing during a match, and the position is kept", not [g for g in got["setup"].after if g.split()[0] in GAME] and
         got["setup"].files.get("position.txt", "").split("\n")[1:2] == ["0 3 1 0 0 0 1 -1 0"]),
        ("one checker can be dragged with both dice", [g for g in got["drag_two_dice"].after if g.split()[0] in GAME] in (["move 24-21 21-20"], ["move 24-23 23-20"])),
        ("our turn rings once, dice and checkers are heard", sounds("drag").count("turn") == 1 and sounds("turn").count("dice") == 1 and sounds("drag").count("checker 1") >= 3),
        ("a move the program makes itself does not ring", "turn" not in sounds("forced")),
        ("an invitation rings, but not from a blocked player, and not with sounds off", sounds("invite") == ["invitation"] and not sounds("blocked") and not sounds("sound_off")),
        ("a match is written down as it is played",
         any(k.endswith("-Bob.txt") and "White 6-4: 24/14 " not in t and "length 7" in t and "White wins 7 point(s)" in t for k, t in got["won"].files.items())),
        ("passwords never reach the session log", all("testpass" not in r.files.get("log", "") for r in got.values())),
    ]
    for k, r in got.items():
        if not r.buttons or overlaps(r):
            print("  buttons of", k, r.buttons, overlaps(r))
    print("  hint_begun:", got["hint_begun"].hints)
    for name, ok in checks:
        print(("  ok    " if ok else "  FAIL  ") + name)
    ok = all(c for _, c in checks)
    if not ok:
        for k, r in got.items():
            print(k, r.login.split(" 1008")[0], "| alone:", r.alone, "| after keys:", r.after)
    for k, r in got.items():
        if overlaps(r):
            print("  overlap in", k, overlaps(r))
    print("online test:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
