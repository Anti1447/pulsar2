#!/usr/bin/env python3
"""Writes random game sequences with the ORIGINAL Ripple code's observations and applied actions, for tests/test_ripple.cpp.
    ripple_parity.py <Ripple-RLBot checkout> <out.json>      (needs rlgym-compat and RocketSim)"""
import json
import sys
from pathlib import Path
import numpy as np

repo, out = Path(sys.argv[1]), sys.argv[2]
sys.path.insert(0, str(repo / 'src'))
from obs import RippleObs, BOOST_LOCATIONS          # noqa: E402
from act import RippleAction, RippleLookupAction    # noqa: E402
from rlgym_compat.math import euler_to_rotation     # noqa: E402

rng = np.random.default_rng(11)
table = RippleLookupAction().lookup_table
jumps = np.where(table[:, 5] == 1)[0]


class Phys:
    def __init__(self, pos, vel, ang, pyr=(0., 0., 0.)):
        self.position, self.linear_velocity, self.angular_velocity = np.array(pos), np.array(vel), np.array(ang)
        self._m = euler_to_rotation(np.array(pyr, dtype=float))

    def rotation_mtx(self):
        return self._m

    def forward(self):
        return self._m[:, 0]

    def up(self):
        return self._m[:, 2]


class Obj:
    pass


def f32(x):
    return np.asarray(x, dtype=np.float32).astype(float).tolist()


episodes = []
for ep in range(240):
    team = int(rng.integers(1, 4))
    n = 2 * team
    own = int(rng.integers(0, 2))
    teams = [own] * team + [1 - own] * team          # the original lists the controlled cars first
    kickoff = ep % 6 == 0
    ground = rng.random(n) < .5
    pads = rng.random(34) < .8
    ball = None
    steps = []
    obs = parser = queue = actions = None
    for t in range(40):
        players = []
        for i in range(n):
            ground[i] ^= rng.random() < .25
            still = kickoff and t == 0
            p = dict(pos=f32(rng.uniform([-4000, -5000, 17], [4000, 5000, 1900])),
                     vel=f32(np.zeros(3) if still else rng.uniform(-2300, 2300, 3)),
                     ang=f32(rng.uniform(-5.5, 5.5, 3)), pyr=f32(rng.uniform([-1.5, -3.14, -3.14], [1.5, 3.14, 3.14])),
                     team=teams[i], ground=bool(ground[i]), has_jumped=bool(rng.random() < .4), has_dj=bool(rng.random() < .2),
                     has_flipped=bool(rng.random() < .2), air_since=float(np.float32(rng.uniform(0, 2))),
                     demoed=bool(rng.random() < .04), boost=float(np.float32(rng.uniform(0, 100))))
            players.append(p)
        if kickoff and t < 3:
            ball = [[0., 0., float(np.float32(92.75))], [0., 0., 0.], [0., 0., 0.]]
        elif ball is None or rng.random() < .15:
            ball = [f32(rng.uniform([-3800, -4800, 100], [3800, 4800, 1800])), f32(rng.uniform(-2000, 2000, 3)), f32(rng.uniform(-5, 5, 3))]
        elif obs is not None:
            nxt = obs.ball_predictions[1]            # free flight: next step is where the original predicted (reuse path)
            ball = [f32(nxt[0:3]), f32(nxt[3:6]), f32(nxt[6:9])]
        pads = pads ^ (rng.random(34) < .06)

        state = Obj()
        state.players = []
        for p in players:
            pl = Obj()
            pl.car_data = Phys(p['pos'], p['vel'], p['ang'], p['pyr'])
            pl.team_num, pl.is_demoed, pl.on_ground = p['team'], p['demoed'], p['ground']
            pl.has_jump = not p['has_jumped']
            pl.has_flip = (not p['has_flipped']) and (not p['has_dj']) and p['air_since'] < 1.25
            pl.boost_amount = p['boost'] / 100
            state.players.append(pl)
        state.ball = Obj()
        state.ball.position, state.ball.linear_velocity, state.ball.angular_velocity = map(np.array, ball)
        state.boost_pads = pads.astype(np.float32)

        if t == 0:
            queue = np.zeros((6, team, 8))
            obs = RippleObs(queue)
            parser = RippleAction(queue)
            obs.reset(state)
            actions = np.nan_to_num(queue[-1], nan=0.).copy()
        obs.pre_step(state, team, elapsed_ticks=4)
        obs.prev_prev_actions[:team] = actions
        expect = [x.astype(float).tolist() for x in obs.current_obs]
        choice = np.where(rng.random(team) < .5, rng.choice(jumps, team), rng.integers(0, len(table), team))
        actions = parser.parse_actions(choice, state)
        steps.append(dict(players=players, ball=ball, pads=[bool(x) for x in pads], choice=[int(c) for c in choice],
                          main=expect[0], others=expect[1], balls=expect[2], actions=expect[3], boosts=expect[4],
                          applied=np.asarray(actions, dtype=float).tolist()))
    episodes.append(dict(controlled=team, steps=steps))

json.dump(dict(table=table.tolist(), episodes=episodes), open(out, 'w'))
print('wrote', out, len(episodes), 'episodes,', sum(len(e['steps']) for e in episodes), 'steps; actions in table', len(table))
