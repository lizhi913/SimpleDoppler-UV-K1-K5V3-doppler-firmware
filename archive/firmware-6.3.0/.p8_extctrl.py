"""加「外部控频」模式：App 通过 USB 直接写 BK4819 频率字时，固件别再抢着写。"""
import io
import re

C = 'App/app/doppler.c'
H = 'App/app/doppler.h'
U = 'App/app/uart.c'

s = io.open(C, encoding='utf-8').read()

# 1) 状态变量
anchor = 'static bool dph_seeded;'
if 'static bool ext_ctrl;' not in s:
    s = s.replace(anchor, anchor + '\nstatic bool ext_ctrl;      /* App 正在用 0x0602 直接写频率字 */', 1)
    print('state var ok')

# 2) 开关函数，放在 SetClock 后面
if 'DOPPLER_SetExtControl' not in s:
    m = re.search(r'bool DOPPLER_SetClock\([^)]*\)\s*\{.*?\n\}\n', s, re.S)
    assert m, 'SetClock not found'
    func = m.group(0)
    add = func + '''
/**
 * 外部控频开关。
 *
 * 打开后固件不再向芯片写频率（RX 每 100 ms、TX 每秒那两次都不做了），
 * 频率完全由 App 通过 0x0602 写 REG_38/39 决定；关掉时把频率交还给
 * 固件自己的 VFO 状态，避免停留在 App 留下的最后一个频点上。
 */
bool DOPPLER_SetExtControl(bool on)
{
    ext_ctrl = on;

    if (!on && phase != DPH_OFF)
    {
        BK4819_SetFrequency(gRxVfo->pRX->Frequency);
        DPH_Tune(cur.freq10);
    }

    return true;
}
'''
    s = s.replace(func, add, 1)
    print('func added')

# 3) tick: TX 分支
old_tx = '''        if (++tx_div >= 100u)
        {
            tx_div = 0;
            DPH_TxApply(off);
        }'''
new_tx = '''        if (!ext_ctrl && ++tx_div >= 100u)
        {
            tx_div = 0;
            DPH_TxApply(off);
        }'''
assert old_tx in s
s = s.replace(old_tx, new_tx, 1)
print('tx guarded')

# 4) tick: RX 分支 —— 只跳过 PLL，pTX 仍然跟着算，按 PTT 才不会打到错的上行
old_rx = '''        tx_div = 0;
        DPH_Tune((uint32_t)((int32_t)cur.freq10 + off / 10));'''
new_rx = '''        tx_div = 0;

        if (!ext_ctrl)
            DPH_Tune((uint32_t)((int32_t)cur.freq10 + off / 10));'''
assert old_rx in s
s = s.replace(old_rx, new_rx, 1)
print('rx guarded')

io.open(C, 'w', encoding='utf-8', newline='\n').write(s)

# 5) 头文件声明
h = io.open(H, encoding='utf-8').read()
if 'DOPPLER_SetExtControl' not in h:
    h = h.replace('bool DOPPLER_SetClock(',
                  'bool DOPPLER_SetExtControl(bool on);\nbool DOPPLER_SetClock(', 1)
    io.open(H, 'w', encoding='utf-8', newline='\n').write(h)
    print('header ok')

# 6) uart 命令 0x0768
u = io.open(U, encoding='utf-8').read()
if '0x0768' not in u:
    m = re.search(r'(#ifdef ENABLE_FEAT_F4HWN_DOPPLER.*?\n)(\s*)case 0x0766:', u, re.S)
    assert m, '0x0766 case not found'
    indent = ' ' * 8
    newcase = (indent + 'case 0x0768:\n'
               + indent + '{\n'
               + indent + '    DOPPLER_SetExtControl(pCmd->Data[0] != 0u);\n'
               + indent + '    Reply.Status = 0u;\n'
               + indent + '    SendReply(Port, &Reply, 6);\n'
               + indent + '    break;\n'
               + indent + '}\n\n')
    u = u.replace(m.group(0), m.group(1) + newcase + m.group(2) + 'case 0x0766:', 1)
    io.open(U, 'w', encoding='utf-8', newline='\n').write(u)
    print('uart case ok')

print('done')
