"""Tiny stand-in for fibs.com, for testing the client's online screens on this PC.

Usage:  python tools/mock_fibs.py [port]      (default 4321 on 127.0.0.1)
Then start the game with FIBSMASTER_FIBS_HOST=127.0.0.1:4321 and connect with any name.
It plays out a login, a few chat/notice lines, a match start and one roll. FIBS does
not send a board after it rolls, so the client has to ask with 'board' (as on fibs.com).
"""
import socket
import sys
import time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 4321


def board(dice=(0, 0), can_move=0):
    pts = [0] * 26
    pts[24], pts[13], pts[8], pts[6] = 2, 5, 3, 5          # You (O, colour 1, 24 -> 1)
    pts[1], pts[12], pts[17], pts[19] = -2, -5, -3, -5     # Bob (X)
    f = ["board", "You", "Bob", "1", "0", "0"] + [str(v) for v in pts]
    f += ["1", str(dice[0]), str(dice[1]), "0", "0", "1", "1", "1", "0", "1", "-1", "0", "25",
          "0", "0", "0", "0", str(can_move), "0", "0", "0"]
    assert len(f) == 53
    return ":".join(f)


def main():
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", PORT))
    srv.listen(1)
    print("mock FIBS on 127.0.0.1:%d" % PORT, flush=True)
    c, _ = srv.accept()
    send = lambda s: c.sendall((s + "\r\n").encode())
    c.sendall(b"WELCOME TO THE MOCK SERVER\r\n  (ascii banner)\r\nlogin: ")
    rolled = False
    buf = b""
    while True:
        try:
            data = c.recv(4096)
        except ConnectionError:
            break
        if not data:
            break
        buf += data
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            cmd = line.decode(errors="replace").strip()
            print("<", cmd if not cmd.startswith("login") else "login ...", flush=True)
            if cmd.startswith("login") or cmd == "guest":
                name = cmd.split()[3] if len(cmd.split()) > 3 else "tester"
                send("1 %s 1700000000 localhost" % name)
                send("2 %s 1 1 0 0 0 0 1 1 120 0 0 0 1 1500.00 1 1 0 0 0 UTC" % name)
                send("3")
                send("Message of the day: be nice.")
                send("4")
                send("5 Bob - - 1 0 1650.50 830 3 1700000000 host MockClient -")
                send("5 alice carol - 0 0 1820.10 4100 0 1700000000 host - -")
                send("5 dave - alice 1 0 1710.00 2500 5 1700000000 host - -")    # ready, but watching
                send("5 erin - - 1 1 1555.00 300 900 1700000000 host - -")       # ready, but away
                send("5 frank - - 0 0 1490.00 150 20 1700000000 host - -")       # not ready
                send("5 %s - - 1 0 1500.00 120 0 1700000000 host JavaFIBS -" % name)
                send("6")
                send("13 TourneyBot *** Tourney starts in 2 minutes ***")
                send("alice and carol start a 5 point match.")
                send("12 Bob hello! want a game?")
                send("** Player Bob has joined you for a 1 point match.")
                send("Starting a new game with Bob.")
                send("You rolled 5, Bob rolled 2")
                send(board())
                time.sleep(0.5)
                send("15 Bob good luck")
                send("You roll 3 and 1.")
                send("Please move 2 pieces.")
                rolled = True
            elif cmd == "board":
                send(board((3, 1), 2) if rolled else board())
            elif cmd.startswith("set boardstyle"):
                send("Value of 'boardstyle' set to 3.")
            elif cmd.startswith("move"):
                send("** (mock) move received: " + cmd)
            elif cmd.startswith("say "):
                send("16 Bob " + cmd[4:])
                send("12 Bob thanks :)")
            elif cmd.startswith("kibitz"):
                send("19 " + cmd[len("kibitz "):])
            elif cmd == "bye":
                c.close()
                return


if __name__ == "__main__":
    main()
