#include <user/config.h>

void RemapLightDash(PPCRegister& r3, PPCRegister& r11)
{
    r11.u64 = ((r3.u32 >> (Config::LightDash == ELightDash::X ? 8 : 15)) & 1) != 0;
}

#ifdef __SWITCH__
#include <hid/hid.h>
#include <kernel/memory.h>

// State 9 of both windows is "finished".

// Sonicteam::SelectWindowTask::Update
PPC_FUNC_IMPL(__imp__sub_8250DFA0);
PPC_FUNC(sub_8250DFA0)
{
    const auto task = ctx.r3.u32;

    __imp__sub_8250DFA0(ctx, base);

    if (PPC_LOAD_U32(task + 0x7C) < 9)
        HID::NotifyDialogOpen();
}

// Sonicteam::PriceListWindowTask::Update (shops)
PPC_FUNC_IMPL(__imp__sub_8250B1B8);
PPC_FUNC(sub_8250B1B8)
{
    const auto task = ctx.r3.u32;

    __imp__sub_8250B1B8(ctx, base);

    if (PPC_LOAD_U32(task + 0x74) < 9)
        HID::NotifyDialogOpen();
}
#endif
