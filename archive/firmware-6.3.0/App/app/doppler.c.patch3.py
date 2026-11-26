import io, re, sys

p = 'doppler.c'
s = io.open(p, encoding='utf-8').read()

# 1) 在 DOPPLER_SetExtControl 之前插入状态查询函数
anchor = """/**
 * 外部控频开关。
"""
assert anchor in s, 'anchor missing'
add = """/**
 * 状态位，给 App 的 0x076A 自检用。
 *
 * bit0 = App 正在接管    bit1 = 正在过境          bit2 = 过境表已加载
 * bit3 = 武装倒计时中    bit4 = 深空表里没有本星（预留，恒 0）
 *
 * 这些量在 doppler.c 里都是 static，uart.c 看不到，所以只能从这里开个口子。
 * 旧固件没有这条命令，App 发 0x076A 会一直等到超时——这正是区分新旧固件的办法。
 */
uint8_t DOPPLER_ExtState(void)
{
    uint8_t f = 0u;

    if (ext_ctrl)            f |= 0x01u;
    if (phase == DPH_RUN)    f |= 0x02u;
    if (table_ok)            f |= 0x04u;
    if (auto_armed)          f |= 0x08u;

    return f;
}

"""
s = s.replace(anchor, add + anchor, 1)

io.open(p, 'w', encoding='utf-8', newline='\n').write(s)
print('doppler.c patched')
