<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/wordmark-dark.png">
  <img src="assets/wordmark-light.png" width="440" alt="FIBS Master">
</picture>

# FIBS Master 1.2

A Windows backgammon program for people who play on [FIBS](http://www.fibs.com), the First Internet
Backgammon Server. You play your own matches by hand, and the program keeps track of how you do: your rating
and your results against every opponent. You can also play against the computer or a second person
on the same PC.

<img src="screenshots/board-zen-garden.png" alt="A FIBS match on the Zen Garden board">

## Special features

- **What the match is worth.** Beside each player: what a win or a loss in this match does to the FIBS rating.
- **Every opponent remembered.** Results, first and latest rating, and rating points won and lost against each player, people and bots
  apart. Add a private note, and it shows when you next meet.
- **Match review and replay.** Play any finished match through again. The GNU Backgammon evaluator shows what each move gave up, what was better,
  and who had the luck.
- **A quiz made of your own mistakes.** The positions you got wrong come back until you have them right.
- **Your performance over time**, match by match, beside your rating, form and results by match length.
- **A tutor** for games against the computer: it stops you before a mistake and says what it would cost.
- **33 boards**, from a green terminal to a Zen garden, and an editor for your own, with your own picture behind it.
- **A guide inside the program** (F1): short topics with pictures and arrows, from the first login to the board editor.
- **Lobby, match chat and public chat** in one panel beside the board, so a game never hides a message.

<table><tr>
<td width="50%"><img src="screenshots/match-review.png" alt="Match review: what was better, and what it cost"><br><sub>Match review: what was better, and what it cost</sub></td>
<td width="50%"><img src="screenshots/opponents.png" alt="Your record against every opponent"><br><sub>Your record against every opponent</sub></td>
</tr></table>
<table><tr>
<td width="50%"><img src="screenshots/quiz.png" alt="The quiz, from your own matches"><br><sub>The quiz, from your own matches</sub></td>
<td width="50%"><img src="screenshots/performance.png" alt="How well you played, match by match"><br><sub>How well you played, match by match</sub></td>
</tr></table>
<table><tr>
<td width="50%"><img src="screenshots/lobby.png" alt="The lobby, with an invitation"><br><sub>The lobby, with an invitation</sub></td>
<td width="50%"><img src="screenshots/tutor.png" alt="The tutor stops you before a mistake"><br><sub>The tutor stops you before a mistake</sub></td>
</tr></table>
<table><tr>
<td width="50%"><img src="screenshots/guide.png" alt="The guide inside the program"><br><sub>The guide inside the program (F1)</sub></td>
<td width="50%"></td>
</tr></table>

### Boards

<table><tr>
<td width="50%"><img src="screenshots/board-neon.png" alt="Neon"><br><sub>Neon</sub></td>
<td width="50%"><img src="screenshots/board-classic.png" alt="Classic, the standard board"><br><sub>Classic, the standard board</sub></td>
</tr></table>
<table><tr>
<td width="50%"><img src="screenshots/boards.png" alt="Eleven to start with"><br><sub>Eleven to start with</sub></td>
<td width="50%"><img src="screenshots/boards-old-school-and-scenic.png" alt="Old-school and scenic"><br><sub>Old-school and scenic</sub></td>
</tr></table>
<table><tr>
<td width="50%"><img src="screenshots/boards-exotic.png" alt="Exotic"><br><sub>Exotic</sub></td>
<td width="50%"><img src="screenshots/board-editor.png" alt="Your own board, with the colour picker"><br><sub>Your own board, with the colour picker</sub></td>
</tr></table>

[More pictures](#more-pictures) are at the end. The players in them are made up.

## Install

Download `FIBSMaster-1.2-setup.exe` from the [latest release](https://github.com/fibsmastersoftware/fibs-master/releases/latest) and run it on 64-bit Windows 10 (version 1809 or later) or Windows 11. Everything is in it: nothing else has to be downloaded,
and it needs no administrator rights. The installer isn't signed, so Windows may say "Windows protected your PC": press **More info**, then
**Run anyway**.

To remove it, use Windows' Settings, Apps. Your results, matches and settings stay in `%APPDATA%\FIBSMaster`; delete that folder too if
you don't want to keep them.

To play on FIBS you need a FIBS account. Against the computer you need none.

## You play your own game

You play your matches on FIBS yourself: FIBS Master never doubles, answers a double or a resignation, joins or invites for you, it
suggests nothing there, and FIBS lists you as `FIBSMaster_V1`. It can save you clicks on forced moves, rolls and the bear-off, much as FIBS's own `automove`, `autoroll` and `greedy`
settings do. Each of these has a switch in Options, and is on unless it says otherwise:

- **Forced moves**: a roll that allows only one play is played for you.
- **Auto-roll**: your dice are rolled when you can't double. When you can, you press Roll or Double.
- **Auto bear-off** (also a box beside the board, to switch during a game): once all your checkers are home and
  there is no contact left, your rolls are played for you by a fixed rule: a die takes a checker off if it can, otherwise it makes
  the move that leaves the most points covered. No analysis is used. Switch it off to play the bear-off yourself. [More about it](#smooth-bear-off)
- **Auto bear-off starts: At the race** (off until you choose it): the same rule plays from the moment the two sides have passed each other, and brings your
  checkers home too. While you could still lose a gammon that counts, the moves stay yours.
- **Auto-roll during bear-off** (off until you switch it on; also a box beside the board): rolls for you while Auto bear-off
  is playing. It gives up your chance to double there. It never answers a double.
- **Auto-reconnect** (FIBS): if the connection drops, you are logged in again. It needs a saved login, and it never
  invites anyone, accepts an invitation or resumes a match by itself.

The first three and Auto-roll during bear-off also work in games on this PC, where there is more: Auto bear-off plays every roll there, as the
suggestions recommend (**GNU**) or by that fixed rule (**Smooth**), and the next game of a match can start by itself.

When a FIBS match is over, **Invite again** (N) on its card sends the same opponent an invitation of the same length.

Move a checker by dragging it, or click it and then where it should go. Before your roll, a right-click anywhere on the board rolls; when all dice are played, it confirms the move. The Double button sits by the cube, away from Roll.

You can also write a greeting (Options, the Online menu, or **Greeting** by the match chat), for example "Hi, good luck!". When a new match starts it waits in the match chat's box, and Enter sends it.
It is off until you write one.

## Smooth bear-off

Smooth is the style of Auto bear-off on FIBS, and one of two in local games. It plays one die at a time, the higher first:

1. If the die can take a checker off, it does.
2. If not, it makes the move that leaves the most home points covered, so that more of the next rolls take checkers off.
3. If several moves do that, it moves from the tallest stack, and then from the highest point.

![The same roll played two ways](assets/guide/smooth.png)

Left: 2-1 to play, and neither die takes a checker off. Middle: moving the rearmost checkers puts all five on the 4 point, and 10 of the 36
next rolls take two or more off. Right: Smooth covers five points, and 25 of the 36 do.

It is a fixed rule: it doesn't calculate, look ahead or ask the engine. Wins in bear-offs that began in computer games, against a perfect opponent
(worked out exactly, [`tools/bearoff_study.cpp`](tools/bearoff_study.cpp)): perfect play 66.0%, Smooth 65.4%, always moving the rearmost checker 64.2%.
When the rule starts as soon as the two sides have passed each other, it gains as well: 50.8% instead of 49.1% in close races
([`tools/race_study.cpp`](tools/race_study.cpp)).

The idea isn't ours. Antonio Ortega described [smoothing](http://www.bkgm.com/articles/Ortega/Smoothing/index.html) in 1993, and Walter Trice gave much the same
rule in [When Not To Bear Off](https://www.gammonvillage.com/backgammon-shop/magazine/articles/when-not-to-bear-off.cfm) (GammonVillage, 2004). Both also explain
the exceptions, which a fixed rule like this one leaves out.

## Sounds

Dice, checkers, a bell when FIBS waits for you, and another for an invitation. Options has Off, Quiet and Normal. There are three
sets: **Wood**, **Classy** (felt, a dice cup and a harp) and **Corny** (a toy box). The program makes every sound itself; there are
no sound files.

A won or lost game ends with a short animation over the board: falling gold leaf, or the lights going down. It never holds
anything up, and a click or key ends it. Options switches it off; Instant speed and Windows' own "Animation effects" switch do too.

## Friends, blocked players and notes

Right-click a player in the lobby, or click a name on the Opponents page or beside the board. **Friends** are listed first with a star, and you
are told when they log in. **Blocked** players are greyed out, and you don't see their chat, shouts or invitations. A **private note** shows
when a match with that player starts; a pencil beside a name on the Opponents page or beside the board means there is one. All of this stays on your PC: nothing is sent to FIBS, and nobody is told.

## People, computers and bots

A player is a bot if their name says so or is a known bot's, or if FIBS reports a client that says so. FIBS lists some players
as `computer_player` or a similar name, which can be a bot or a person with a program's help, so the lobby shows them as "computer"; your results count them with the bots. The client of the last
time counts, so nobody keeps a label for good. Click a name on the Opponents page, or right-click one in the lobby, to mark
that player as a person or a bot yourself; your mark always wins.

## Side panel

The game information, chat and lobby stand right of the board, or left of it (Options, Side panel). Drag the edge to change the width.

## Boards

Key V shows the boards, on four tabs:

- **Boards**: the classic one, five colour schemes (Walnut Club, Tournament Felt, Midnight, Coastal, Rosewood & Brass) and
  five art styles (Handcrafted Wood, Ink Sketch, Art Deco, Pixel Arcade, Neon).
- **Old-school and scenic**: four in the spirit of the FIBS programs of the nineties (Old Mac, Grey Desktop, Green Terminal,
  Amber Terminal) and six with a scene behind the whole board (Nebula, Under the Sea, Northern Lights, City at Night, Desert
  Sunset, Zen Garden).
- **Exotic**: twelve more scenes in as many styles (Riad Tiles, Great Wave, Volcano, Stained Glass, Persian Carpet, On the
  Nile, Koi Pond, Crystal Cave, Glowing Forest, Lantern Night, Clockwork, Peacock).
- **My boards**: up to eleven of your own. Start from a copy of any board, name it, and change it beside the live board.

In the editor, **Colours** has a colour picker for the frame, the board, the points and the checkers. **Background** takes
your own picture: a JPG or PNG up to 20 MB, at least 1280 x 720 and at most 8000 pixels on the longest side. Any shape works.
It fills the board; drag it to move it, zoom with the mouse wheel or the slider, dim it, and choose how solid the points are.
The picture is copied to the program's data folder (made smaller if it is longer than 3840 pixels) and stays on this PC.

All the art is drawn by the program from shapes; there are no image files.

## What it tracks

- **Progress** (key P): rating after each match, rating per hour of play, form, results by match length,
  and results compared with what the FIBS rating formula expected.
- **Opponents** (P, then Tab): matches, games, win rate, average points per game, first and latest rating, and
  rating points won, lost and per match for each opponent. People and bots are listed apart, each with their own totals. Click a heading to sort.
- **Lobby** (L): your record against each player who is online.
- **During a match**: what the match is worth to your rating, and your record against this opponent.
- **Dice**: statistics for local dice and for the dice FIBS rolls.

## Matches: replay and review

Every match you play is kept, on FIBS and against the computer (key M, or Review when a match ends). Play it through
again step by step on the board. GNU Backgammon's evaluator goes over it and shows for each move, double, take and drop what it
gave up and what was better (as arrows), how lucky each roll was, and totals for both players. Key M jumps to your next
mistake. **Save as .mat** writes the match as a file for GNU Backgammon, eXtreme Gammon and similar programs. A game that was joined in the
middle (a resumed match) can be reviewed but doesn't fit in a .mat file.

The review runs only when you are not playing on FIBS, and never on a FIBS match that was left and can still be resumed.

## Mistakes, quiz and performance

Matches are reviewed on their own when a page that needs it is open, or when you leave the program alone for a while. Reviews are kept.

- **My mistakes** (key Q) lists every mistake and blunder the review found in your matches. The **quiz** puts you back in
  those positions and asks again. A position comes back until you have it right three times in a row.
- **Performance** (P, then Tab, or the Study menu) shows how well you played each match, not whether you won: the points given up per decision, times 500.
  Lower is better. It is meant like the performance rating of other programs, but GNU Backgammon is the judge here, so the numbers differ a little.

## Setting up a position

Key E. Click to add checkers, right-click to take them off, drag to move them, and choose dice, score and cube. You get the five best plays
with what each one costs, or, without dice, whether to double and whether to take. On the replay page, key E takes the position over.

The engine gives no answer here while you play on FIBS or watch a match.

## Tutor

Off until you switch it on in Options, and only in games on this PC. It stops you once before a doubtful move or cube decision and says
what it would cost. Take the move back, or do the same again to go on.

## FIBS lobby

The **Lobby** button beside the board (or key L, or Ctrl+L while typing in the chat) opens the lobby in the place of the game panel;
**Back to game** closes it. It closes by itself when a match starts. Invitations are at the top, then the players with their
status, then the messages. The box at the bottom takes any FIBS command.

The switches **Server text** and **Game plays** hide FIBS's own lines and the rolls, moves and results. People, invitations,
notices and the answers to your own commands always show. The size of the text is in Options.

Drag the edge between the board and the panel to change its width. The board keeps its proportions in every window size.

Right-click a player you have an unfinished match with to resume it: the menu shows its length and score. The other player still
has to accept.

Select a player, choose the length and press **Invite**. The lobby shows how long you have been waiting, with a **Cancel** button.
FIBS has no command to withdraw an invitation, so after Cancel the other player can still accept until you invite someone else.
If they do, you are told why the match started. FIBS also wants a pause between two invitations: if you are too quick, the
second one is sent again after a few seconds, unless you cancel it.

## Watching

In the lobby, select a player and press **Watch** (or right-click a player who is in a match). The match is shown on the
board as FIBS sends it. Nothing you press there can act on a match, and there is no engine advice on a match being played.

The chat is there too, with the same views. **All** writes to both players and everyone watching (FIBS's `kibitz`), **Watchers**
only to the others watching (`whisper`), and a player's name to that player alone (`tell`). The line over the box says who will read it.
When the match ends or you stop watching, the box stops sending and says so.

## The opponent's dice

On FIBS the opponent's roll shows under the cube information before their checkers move, however fast they play, and stays there until
you roll. It also says when they can't move. A roll of yours that can't be
moved, such as one that doesn't enter from the bar, stays beside theirs until your next roll. When you watch a match, the latest roll shows there.

## Waiting for an opponent

When nothing has happened in your match for 20 seconds, the program says who it waits for and how long it has been. It offers
**Leave match** after a minute, for a bot after 20 seconds, and for a bot that says nothing in a match FIBS has just reloaded after 6: FIBS saves the match, your rating stays, and you can invite the same player again to finish it.

## Chat

Two chats share the panel beside the board (key C switches): **Match** goes to your opponent, **Public** goes to everyone
on FIBS, and **Both** shows the two together with each line marked. In Both you write to your opponent; **To everyone...** sends
the next line to all of FIBS, and then it is your opponent again. The box says who will read what you type, and each chat keeps its own unsent text. Public chat can be muted.
The lobby has the same public chat.

## Suggestions

Suggestions work in games on this PC, not in FIBS matches. The best move is shown with arrows on the board. Before your roll you are told whether to double, or that you are
too good to double, and when you are doubled, whether to take or drop. Key H switches this on and off.

While you play or watch a match on FIBS, the engine rests everywhere in the program: no suggestions, tutor, computer opponent, review, quiz or position setup.

**Analysis depth** (Options) is GNU 2-ply, or GNU 3-ply for a deeper second look at suggestions, match reviews and position setup.
The 2-ply suggestion shows at once, marked "checking 3-ply", mostly for 1 to 6 seconds. It then changes only if 3-ply finds a clearly better
play (more than 0.01 points) and you haven't begun to move; the text says when it was updated. eXtreme Gammon counts one more: its
3-ply is GNU's 2-ply. Suggestions, match reviews and 3-ply run in processes of their own without a window (`FIBSMaster.exe --engine`), so the board never waits; they end with the program.

## Playing against the computer

Seven strengths, from Beginner to World class (GNU 2-ply) and Grandmaster (GNU 3-ply, which takes seconds to move), using the GNU Backgammon evaluator and neural net. GNU also judges the doubling cube
at every strength; the weaker ones make small mistakes with it. Local dice come
from the Windows system random number generator, or you can roll real dice and type them in.

## Build

Needs Windows 10 or 11 and the Visual Studio C++ Build Tools (with CMake and Ninja).

```powershell
.\build.ps1
```

This builds, runs the unit tests, and puts the program in `bin\`. Keep `nngnubg.weights` next to
`FIBSMaster.exe`.

`.\build.ps1 -Installer` also makes the installer, in `dist\`. That needs [Inno Setup 6](https://jrsoftware.org/isinfo.php).

The FIBS client is tested against a scripted server on your own PC, never against fibs.com. This needs Python:

```powershell
.\build.ps1 -NoInstall
python tools\online_test.py
```

**Rule for every test that opens the program:** it must never be in the way of the person at the PC. `tools/hidden.py` runs it
on a Windows desktop of its own that nobody sees, and importing `online_test.py` does that by itself. No test takes the focus or uses the real
mouse, keyboard or clipboard. What can't be tested that way is tried by hand.

`review.exe nngnubg.weights file` (built with the tests) prints the review of a kept match.

## Your data

Settings, results, matches and session logs are in `%APPDATA%\FIBSMaster`. If you choose to save your FIBS password, it goes
to Windows Credential Manager and is never written to a file or a log. FIBS itself uses an unencrypted
connection, so don't use a password there that you use anywhere else.

FIBS allows one account per person, so FIBS Master offers only the login you used last.

## More pictures

<table><tr>
<td width="50%"><img src="screenshots/options.png" alt="Options"><br><sub>Options</sub></td>
<td width="50%"><img src="screenshots/progress.png" alt="Progress: rating, form and results"><br><sub>Progress: rating, form and results</sub></td>
</tr></table>
<table><tr>
<td width="50%"><img src="screenshots/suggestions.png" alt="Suggestions in a game against the computer"><br><sub>Suggestions in a game against the computer</sub></td>
<td width="50%"><img src="screenshots/position-setup.png" alt="Set up any position"><br><sub>Set up any position</sub></td>
</tr></table>
<table><tr>
<td width="50%"><img src="screenshots/watching.png" alt="Watching a match, with its chat"><br><sub>Watching a match, with its chat</sub></td>
<td width="50%"><img src="screenshots/match-won.png" alt="A match won"><br><sub>A match won</sub></td>
</tr></table>

## Licence

GNU General Public License, version 3: see [LICENSE](LICENSE). FIBS Master contains the GNU Backgammon evaluator, which is under
that licence, so the whole program is too. Anyone who passes on the program must also offer its source code under the same licence.
It comes without any warranty. [THIRD-PARTY.md](THIRD-PARTY.md) lists what others wrote, and their terms.

FIBS Master is not connected with FIBS or the GNU Backgammon project.
