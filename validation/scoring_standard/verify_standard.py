"""Reference checks for the disabled engineering proposal, not production scoring."""
import json, math
from pathlib import Path
c=json.loads((Path(__file__).resolve().parents[2]/"examples/squat-engineering-v0.1.json").read_text(encoding="utf-8"))
def rom_score(rom):
    if not math.isfinite(rom) or rom<0: return None
    return 10*min(rom/c["targetRomDeg"],1)
def symmetry_score(left,right):
    if not all(math.isfinite(v) and v>=0 for v in (left,right)) or max(left,right)<=1e-6: return None
    d=abs(left-right)/max(left,right)
    a,b=c["symmetryFullCreditDifference"],c["symmetryZeroCreditDifference"]
    return 10 if d<=a else 0 if d>=b else 10*(b-d)/(b-a)
def composite(rom,symmetry,trunk):
    if not(c["enabled"] and c["teamApproved"] and c["viewProtocolConfirmed"] and c["trunk"]["enabled"] and c["trunk"]["definitionConfirmed"]): return None
    if any(v is None for v in (rom,symmetry,trunk)): return None
    w=c["weights"]
    return rom*w["rom"]+symmetry*w["symmetry"]+trunk*w["trunk"]
def grade(score):
    return "未评分" if score is None else "A" if score>=c["grades"]["A"] else "B" if score>=c["grades"]["B"] else "C"
assert c["version"]=="squat-engineering-v0.1"
assert c["enabled"] is False and c["teamApproved"] is False
assert c["trunk"]["fullCreditDeg"] is None and c["trunk"]["zeroCreditDeg"] is None
assert math.isclose(sum(c["weights"].values()),1)
for value,expected in [(0,0),(72,8),(90,10),(120,10)]: assert math.isclose(rom_score(value),expected)
for left,right,expected in [(100,100,10),(100,90,10),(100,80,5),(100,70,0),(100,0,0)]:
    assert math.isclose(symmetry_score(left,right),expected,abs_tol=1e-9)
    assert math.isclose(symmetry_score(right,left),expected,abs_tol=1e-9)
assert symmetry_score(0,0) is None and symmetry_score(float("nan"),90) is None
assert rom_score(-1) is None and rom_score(float("inf")) is None
assert composite(10,10,10) is None and composite(10,10,None) is None
assert [grade(v) for v in [None,8,7.999,6,5.999]]==["未评分","A","B","B","C"]
print("PASS: proposal parameters, ROM/symmetry boundaries, missing data, grades and disabled composite")
