# A stand-in for torch_scatter's scatter(), in plain PyTorch (scatter_reduce),
# for a trial only: it lets PhysicsNeMo's MeshGraphNet run where the compiled
# torch_scatter does not build (ROCm 10.2, 2026-12-13).
import torch
__version__ = "2.1.2"

def scatter(src, index, dim=0, out=None, dim_size=None, reduce="sum"):
    assert dim == 0 and out is None
    size = list(src.shape)
    size[0] = int(index.max()) + 1 if dim_size is None else dim_size
    idx = index.view(-1, *([1] * (src.dim() - 1))).expand_as(src)
    out = torch.zeros(size, dtype=src.dtype, device=src.device)
    op = {"sum": "sum", "add": "sum", "mean": "mean", "max": "amax", "min": "amin"}[reduce]
    return out.scatter_reduce(0, idx, src, reduce=op, include_self=False)
