"""Launch the separately built game viewer on a recorded trace; importing the SDK needs no graphics.

The game re-simulates the trace through the same FightEnv the SDK used and checks every recorded
state hash while rendering (``--replay``). Exit codes of the game (returned with ``--wait``):
0 = every step reproduced, 3 = a state hash mismatch, 2 = the trace could not be loaded.
"""
import argparse
import os
from pathlib import Path
import subprocess


def build_command(game: Path, trace: Path, speed: float | None = None, exit_when_done: bool = False) -> list[str]:
    command = [str(game), '--replay', str(trace)]
    if speed is not None:
        command += ['--replay-speed', repr(float(speed))]
    if exit_when_done:
        command.append('--replay-exit')
    return command


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(prog='ufc-watch', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('trace', help='a .ufctrace file written by the SDK or ufc-eval')
    parser.add_argument('--game', default=os.environ.get('UFC_GAME'),
                        help='path to UFC_Championship(.exe); defaults to the UFC_GAME environment variable')
    parser.add_argument('--speed', type=float, default=None, help='control steps per rendered 1/60 s (e.g. 2)')
    parser.add_argument('--exit-when-done', action='store_true', help='close the game when the replay ends')
    parser.add_argument('--wait', action='store_true',
                        help='wait for the game and return its exit code (implies --exit-when-done)')
    args = parser.parse_args(argv)
    if not args.game:
        parser.error('Pass --game PATH_TO_EXE or set UFC_GAME')
    if args.speed is not None and not (0.0 < args.speed <= 64.0):
        parser.error('--speed must be in (0, 64]')
    trace = Path(args.trace).resolve()
    game = Path(args.game).resolve()
    if not trace.is_file():
        parser.error('Trace file does not exist')
    if not game.is_file():
        parser.error('Game executable does not exist')
    command = build_command(game, trace, args.speed, args.exit_when_done or args.wait)
    process = subprocess.Popen(command, cwd=game.parent)
    if args.wait:
        return process.wait()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
