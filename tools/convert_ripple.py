#!/usr/bin/env python3
"""Rebuilds Ripple v1.1's policy from its shipped ONNX file as a TorchScript module for the C++ opponent, and checks it against
onnxruntime. Ripple (c) Rolv, CC BY-NC-SA 4.0 (https://github.com/Rolv-Arild/Ripple-RLBot): keep the attribution with the output.
    convert_ripple.py <ripple-v1.1.onnx> <out.pt>
"""
import sys
import numpy as np
import onnx
import onnxruntime as ort
import torch
from onnx import numpy_helper
from torch import nn

src, out = sys.argv[1], sys.argv[2]
model = onnx.load(src)
init = {t.name: torch.from_numpy(np.array(numpy_helper.to_array(t))) for t in model.graph.initializer}
nodes = list(model.graph.node)
consumers = {}
for n in nodes:
    for i in n.input:
        consumers.setdefault(i, []).append(n)


def bias_after(node):
    add = [c for c in consumers[node.output[0]] if c.op_type == 'Add']
    assert len(add) == 1, node
    names = [i for i in add[0].input if i in init]
    assert len(names) == 1, add[0]
    return names[0]


linear = {}  # bias name -> weight in torch (out, in) layout
for n in nodes:
    if n.op_type == 'Gemm':
        attrs = {a.name: onnx.helper.get_attribute_value(a) for a in n.attribute}
        assert attrs.get('transB') == 1 and attrs.get('alpha', 1.0) == 1.0 and attrs.get('beta', 1.0) == 1.0, attrs
        linear[n.input[2]] = init[n.input[1]]
    elif n.op_type == 'MatMul' and n.input[1] in init and n.input[1] != 'permute':
        linear[bias_after(n)] = init[n.input[1]].T


def make_linear(bias):
    w, b = linear[bias], init[bias]
    layer = nn.Linear(w.shape[1], w.shape[0])
    layer.weight.data.copy_(w)
    layer.bias.data.copy_(b)
    return layer


def make_mlp(prefix):
    layers = []
    for k, idx in enumerate((0, 2, 4, 6)):
        if k:
            layers.append(nn.GELU())
        layers.append(make_linear(f'{prefix}.{idx}.bias'))
    return nn.Sequential(*layers)


def make_norm(prefix):
    w, b = init[prefix + '.weight'], init[prefix + '.bias']
    layer = nn.LayerNorm(w.shape[0])
    layer.weight.data.copy_(w)
    layer.bias.data.copy_(b)
    return layer


class CrossAttention(nn.Module):
    def __init__(self, i, query_bias, kv_bias):
        super().__init__()
        p = f'layers.{i}.'
        w = init[p + 'attn.in_proj_weight']
        dim = w.shape[1]
        self.heads = 4
        self.norm_q = make_norm(p + 'norm_q')
        self.norm_kv = make_norm(p + 'norm_kv')
        self.norm_qkv = make_norm(p + 'norm_qkv')
        self.query = nn.Linear(dim, dim)
        self.query.weight.data.copy_(w[:dim])
        self.query.bias.data.copy_(init[query_bias])
        self.key_value = nn.Linear(dim, 2 * dim)
        self.key_value.weight.data.copy_(w[dim:])
        self.key_value.bias.data.copy_(init[kv_bias])
        self.out_proj = make_linear(p + 'attn.out_proj.bias')
        self.mlp = nn.Sequential(make_linear(p + 'mlp.0.bias'), nn.GELU(), make_linear(p + 'mlp.2.bias'))

    def forward(self, q, kv, mask):
        batch, dim = q.shape[0], q.shape[2]
        head = dim // self.heads
        qn, kvn = self.norm_q(q), self.norm_kv(kv)
        query = self.query(qn).reshape(batch, 1, self.heads, head).transpose(1, 2)
        key, value = self.key_value(kvn).split(dim, dim=-1)
        key = key.reshape(batch, -1, self.heads, head).transpose(1, 2)
        value = value.reshape(batch, -1, self.heads, head).transpose(1, 2)
        scores = torch.matmul(query / float(head) ** 0.5, key.transpose(-2, -1))
        scores = scores.masked_fill(mask.unsqueeze(1).unsqueeze(1), float('-inf'))
        attended = torch.matmul(scores.softmax(-1), value).transpose(1, 2).reshape(batch, 1, dim)
        result = q + self.out_proj(attended)
        return result + self.mlp(self.norm_qkv(result))


# the per-layer query / key-value biases are slices the exporter renamed: take them from the nodes that add them
attn_bias = []
for i in range(4):
    found = []
    for n in nodes:
        if n.op_type == 'MatMul' and n.input[1] not in init:
            produced = next((m for m in nodes if n.input[1] in m.output), None)
            if produced is not None and produced.op_type == 'Transpose':
                sl = next((m for m in nodes if produced.input[0] in m.output), None)
                if sl is not None and sl.op_type == 'Slice' and sl.input[0] == f'layers.{i}.attn.in_proj_weight':
                    found.append(bias_after(n))
    assert len(found) == 2, (i, found)
    found.sort(key=lambda name: init[name].shape[0])
    attn_bias.append(found)


class Ripple(nn.Module):
    def __init__(self):
        super().__init__()
        self.main_player_processor = make_mlp('main_player_processor')
        self.other_players_processor = make_mlp('other_players_processor')
        self.ball_processor = make_mlp('ball_processor')
        self.action_queue_processor = make_mlp('action_queue_processor')
        self.boost_processor = make_mlp('boost_processor')
        self.layers = nn.ModuleList(CrossAttention(i, *attn_bias[i]) for i in range(4))
        self.state_norm = make_norm('state_norm')
        self.register_buffer('action_embeddings', init['permute'].T.clone())
        self.register_buffer('invert_map', init['val_545' if 'val_545' in init else ''].reshape(-1).clone())

    def forward(self, main, others, ball, actions, boosts):
        mask = torch.cat((others[:, :, 15] == 0, torch.zeros((main.shape[0], 3), dtype=torch.bool, device=main.device)), dim=1)
        query = self.main_player_processor(main[:, :30]).unsqueeze(1)
        kv = torch.cat((self.other_players_processor(others), self.ball_processor(ball.reshape(-1, 1, 54)),
                        self.action_queue_processor(actions.reshape(-1, 1, 48)),
                        self.boost_processor(boosts).amax(dim=1, keepdim=True)), dim=1)
        for layer in self.layers:
            query = layer(query, kv, mask)
        logits = self.state_norm(query.squeeze(1)) @ self.action_embeddings.T
        return torch.where(main[:, 30:31] > 0.5, logits.index_select(1, self.invert_map), logits)


net = Ripple().eval()
scripted = torch.jit.freeze(torch.jit.script(net))
options = ort.SessionOptions()
options.intra_op_num_threads = options.inter_op_num_threads = 1
session = ort.InferenceSession(src, options, providers=['CPUExecutionProvider'])
rng = np.random.default_rng(7)
worst, rows, argmax_same = 0.0, 0, 0
for batch in (1, 2, 3, 6, 8):
    for _ in range(80):
        obs = [rng.normal(size=s).astype(np.float32) for s in ((batch, 32), (batch, 5, 21), (batch, 6, 9), (batch, 6, 8), (batch, 34, 5))]
        obs[1][:, :, 15] = rng.choice([-1, 0, 1], size=(batch, 5))
        obs[0][:, 30] = rng.integers(0, 2, size=batch)
        want = session.run(None, dict(zip(('main', 'others', 'ball', 'actions', 'boosts'), obs)))[0]
        with torch.inference_mode():
            got = scripted(*[torch.from_numpy(x) for x in obs]).numpy()
        worst = max(worst, float(np.abs(got - want).max()))
        rows += batch
        argmax_same += int((got.argmax(-1) == want.argmax(-1)).sum())
print(f'checked {rows} rows: max logit difference {worst:.2e}, same top action {argmax_same}/{rows}, actions {got.shape[1]}')
assert worst < 5e-4 and argmax_same == rows, 'conversion does not match the original'
scripted.save(out)
print('saved', out)
