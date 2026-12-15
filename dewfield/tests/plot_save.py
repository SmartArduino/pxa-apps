# SPDX-License-Identifier: MIT
"""Independent plot decoder for simulator save assertions."""
def plot_bytes(raw):
    if len(raw)!=960:
        return b''
    if raw[4]==11:
        return raw[98:178]
    assert raw[4]==12
    result=bytearray()
    for start in range(110,242,3):
        group=int.from_bytes(raw[start:start+3],'little')
        for slot in range(4):
            code=(group>>(6*slot))&63
            wet,stage=divmod(code,32)
            crop,growth=divmod(stage-2,6) if stage>1 else (-1,0)
            result.append(int(stage!=0)|((crop+1)<<1)|(growth<<4)|(wet<<7))
    return bytes(result)
