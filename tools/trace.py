"""누리 원본 PDF의 곡선을 부위별 점으로 바꿔 src/nuri.jubo를 만든다.
쓰는 법: pdftocairo -svg 누리.pdf 누리.svg && python3 tools/trace.py 누리.svg > src/nuri.jubo
좌표: 원본 큰 그림의 점 단위. 발바닥 가운데가 (0, 0), 아래쪽이 +."""
import re, sys
svg = open(sys.argv[1]).read()
D = [re.search(r' d="([^"]*)"', a)[1] for a in re.findall(r'<path\b([^>]*)>', svg)]
X0, Y0, N = 262.0, 554.5, 10

def subs(i):
    out = []
    for c, a in re.findall(r'([MLCZ])([^MLCZ]*)', D[i]):
        v = [float(x) for x in a.split()]
        if c == 'M': out.append([(c, v)])
        elif c != 'Z': out[-1].append((c, v))
    return [o for o in out if len(o) > 1]
def curve(a, b, c, d, n=N): return [tuple((1-t)**3*p + 3*(1-t)**2*t*q + 3*(1-t)*t*t*r + t**3*s for p, q, r, s in zip(a, b, c, d)) for t in [k / n for k in range(1, n + 1)]]
def walk(sub, lo=0, hi=None):
    """lo번째 점에서 hi번째 점까지 따라간 점들"""
    hi = len(sub) - 1 if hi is None else hi
    p = [tuple(sub[lo][1][-2:])]
    for c, v in sub[lo + 1:hi + 1]: p += [tuple(v)] if c == 'L' else curve(p[-1], v[:2], v[2:4], v[4:])
    return p
big = lambda p: p
# 작은 두 그림을 얼굴 크기에 맞춰 큰 그림 자리로 옮긴다.
smile = lambda p: [((x - 546.0) * 2.04 + 109.0, (y - 65.0) * 2.0 + 160.0) for x, y in p]
phone = lambda p: [((x - 567.0) * 1.817 + 109.0, (y - 326.0) * 1.8175 + 160.0) for x, y in p]

b, w, m = subs(54)[2], subs(82)[2], subs(59)[0]
ph = subs(64)[3]
end = lambda s, i: tuple(s[i][1][-2:])
large = lambda i: max(subs(i), key=lambda q: max(v[-1] for _, v in q) - min(v[-1] for _, v in q))
parts = [
    # 팔이 붙은 자리는 원본에 선이 없어서 부드럽게 잇는다.
    ('BODY', '몸', walk(b, 0, 3) + curve(end(b, 3), b[4][1][:2], (100, 408), end(b, 19), 20) + walk(b, 19, 28)[1:] + curve(end(b, 28), (404, 346), (399, 362), end(b, 45)) + walk(b, 45, 48)[1:-1], big),
    ('FACE', '얼굴', walk(subs(54)[1]), big),
    ('BADGE', '배지', walk(subs(54)[0]), big),
    ('FOOT_L', '왼발', walk(subs(40)[0]), big), ('FOOT_R', '오른발', walk(subs(39)[0]), big),
    ('ARM_L', '왼팔(열린 선)', walk(b, 9, 16), big),
    ('ARM_R', '오른팔, 손 편 모양', walk(b, 30, 43), big),
    ('ARM_UP', '오른팔, 든 모양', walk(w, 20, 25), lambda p: [(x - 18, y) for x, y in smile(p)] + [(415, 366), (400, 380)]),
    ('EYE_L', '왼눈', walk(large(49)), big), ('EYE_R', '오른눈', walk(large(51)), big),
    ('GLINT_L', '눈빛', walk(subs(50)[0]), big), ('GLINT_R', '눈빛', walk(subs(52)[0]), big),
    ('BROW_L', '눈썹', walk(subs(43)[0]), big), ('BROW_R', '눈썹', walk(subs(44)[0]), big),
    ('SMILE', '다문 입', walk(subs(42)[0]), big),
    ('CHEEK_1', '볼', walk(subs(45)[0]), big), ('CHEEK_2', '볼', walk(subs(47)[0]), big),
    ('CHEEK_3', '볼', walk(subs(46)[0]), big), ('CHEEK_4', '볼', walk(subs(48)[0]), big),
    ('ARC_L', '웃는 눈', walk(subs(87)[0]), smile), ('ARC_R', '웃는 눈', walk(subs(88)[0]), smile),
    ('MOUTH', '벌린 입', walk(subs(93)[1]), smile), ('TONGUE', '입속', walk(subs(94)[0]), smile),
    ('MARK_1', '반짝 표시', walk(subs(5)[0]), smile), ('MARK_2', '반짝 표시', walk(subs(4)[0]), smile), ('MARK_3', '반짝 표시', walk(subs(6)[0]), smile),
    ('FIST', '턱에 댄 손', walk(m), phone),
    ('PHONE', '휴대폰', walk(ph, 1, 7) + [(748.5, 465.0), (742.0, 469.5)], phone),
    ('LENS_1', '카메라', walk(subs(65)[0]), phone), ('LENS_2', '카메라', walk(subs(66)[0]), phone), ('LENS_3', '카메라', walk(subs(67)[0]), phone),
    ('GRIP', '휴대폰 쥔 손', walk(subs(60)[0]), phone),
]
print('// 누리의 생김새. tools/trace.py가 원본 그림에서 뽑았다. 손으로 고치지 않는다.\n// 점은 x, y 차례. 발바닥 가운데가 (0, 0), 아래쪽이 +.')
for i, p in enumerate(parts): print(f'const {p[0]} = {i}    // {p[1]}')
print('\nfn shapes() -> [[f64]] {\n    return [')
for name, _, pts, move in parts:
    out = []
    for x, y in move(pts):
        q = (round(x - X0, 1), round(y - Y0, 1))
        if not out or out[-1] != q: out.append(q)
    print('        [' + ', '.join(f'{x}, {y}' for x, y in out) + '],')
print('    ]\n}')
