"""Pack indexed texels into literal spans and short backwards copies."""
from collections import defaultdict, deque


def pack(pixels):
    pixels = bytes(pixels)
    recent = defaultdict(lambda: deque(maxlen=64))
    out = bytearray()
    literal = bytearray()

    def flush():
        if literal:
            out.append(len(literal) - 1)
            out.extend(literal)
            literal.clear()

    pos = 0
    while pos < len(pixels):
        best = distance = 0
        key = pixels[pos:pos+3]
        limit = min(130, len(pixels)-pos)
        if limit >= 3:
            for start in reversed(recent[key]):
                if pos-start > 65535:
                    break
                length = 3
                while length < limit and pixels[start+length] == pixels[pos+length]:
                    length += 1
                if length > best:
                    best, distance = length, pos-start
                    if best == limit:
                        break
        if best > 3:
            flush()
            out.extend((128+best-3, distance & 255, distance >> 8))
        else:
            best = 1
            literal.append(pixels[pos])
            if len(literal) == 128:
                flush()
        for index in range(pos, pos+best):
            recent[pixels[index:index+3]].append(index)
        pos += best
    flush()
    return out


def write_array(stream, name, data):
    stream.write(f'inline constexpr uint8_t {name}[]={{\n')
    for start in range(0,len(data),128):
        stream.write(','.join(map(str,data[start:start+128]))+',\n')
    stream.write('};\n')
