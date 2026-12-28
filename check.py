"""윈도우 실행 파일의 재배치 표 검사. 64비트 파일에 32비트 재배치(종류 3)가 있으면 주소가 바뀔 때 기계어가 망가진다."""
import struct, sys
d = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', d, 60)[0]
count, opt = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
flags = struct.unpack_from('<H', d, pe + 24 + 70)[0]
at, size = struct.unpack_from('<II', d, pe + 24 + 112 + 5 * 8)
for i in range(count):
    vs, va, rs, raw = struct.unpack_from('<IIII', d, pe + 24 + opt + i * 40 + 8)
    if va <= at < va + max(vs, rs): at += raw - va; break
end, good, bad = at + size, 0, 0
while at + 8 <= end:
    page, n = struct.unpack_from('<II', d, at)
    if n < 8: break
    for x in struct.unpack_from('<%dH' % ((n - 8) // 2), d, at + 8):
        if x >> 12 == 10: good += 1
        elif x >> 12: bad += 1; print('잘못된 재배치', hex(page + (x & 4095)), '종류', x >> 12)
    at += n
print('재배치', good, '잘못', bad, '주소 무작위', bool(flags & 0x40))
sys.exit(1 if bad or not good or not flags & 0x40 else 0)
