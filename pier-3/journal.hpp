#pragma once
#include "simulation.hpp"
#include <string_view>

namespace tide {
struct Note {
    std::u32string_view task, lead, clue, next;
};
// The same objective titles are used on the street and in the casebook.
// Pages record only what Yuan could already know at this point.
inline Note caseNote(int step, int ending, bool en) {
    switch (step) {
    case 0:
        return en ? Note{U"Find Tong", U"West Point, HK  1995", U"Kowloon ferry is tied up.",
                         U"Meet Tong at the cafe."}
                  : Note{U"去冰室", U"香港西环  一九九五年", U"西环往九龙的渡轮停航了。",
                         U"去街西冰室找阿棠。"};
    case 1:
        return en ? Note{U"Find Hai", U"Pier 03 has lost power.", U"Hai was on watch.",
                         U"Ask him in the warehouse."}
                  : Note{U"找海叔", U"三号泊位的引航灯跳闸。", U"海叔昨晚在码头值班。",
                         U"到西北仓库找他。"};
    case 2:
        return en ? Note{U"Get tape", U"The lamp fuse blew.", U"Hai saved the last call.",
                         U"Find the tape upstairs."}
                  : Note{U"仓库上楼", U"引航灯的保险丝烧了。", U"海叔录下了故障前的通话。",
                         U"沿仓库楼梯上楼取录音带。"};
    case 3:
        return en ? Note{U"Buy fuse", U"Hai advanced 20 for parts.", U"Short? Make a delivery.",
                         U"Buy a fuse on South St."}
                  : Note{U"买保险丝", U"海叔垫了二十元材料费。", U"钱不够，可先去仓库送件。",
                         U"到南街旧铺买灯用保险丝。"};
    case 4:
        return en ? Note{U"Tune radio", U"The tape mentions CH 93.", U"Ask before restoring power.",
                         U"Tune the radio upstairs."}
                  : Note{U"调到93台", U"录音里提到了九三频道。", U"合闸前要先听调度指令。",
                         U"到旧铺楼上调到九三台。"};
    case 5:
        return en ? Note{U"Fix lights", U"Dispatch: isolate the tap.", U"Then fit the new fuse.",
                         U"Use the box at Pier 03."}
                  : Note{U"码头送电", U"调度说灯线上接了临时线。", U"先断临时线，再换保险丝。",
                         U"去三号门架东边的电箱。"};
    case 6:
        return en ? Note{U"West log", U"The lights work again.", U"The loose lead is tagged 7.",
                         U"Read the west yard log."}
                  : Note{U"西港查单", U"引航灯复明，临时线已断。", U"线头的铅封上刻着七号。",
                         U"到西环货场查七号派工单。"};
    case 7:
        return en ? Note{U"East meter", U"Line 7 fed the cold store.", U"No truck plate on file.",
                         U"Check its meter out east."}
                  : Note{U"查冷库表", U"七号单给东区冷库临时供电。", U"海叔签了名，车牌却空着。",
                         U"去北角冷库核对电表。"};
    case 8:
        return en ? Note{U"Get power", U"The backup never arrived.", U"Stop at the west yard.",
                         U"Via the hill. Stop in 48s."}
                  : Note{U"西港取机", U"备用机没到，冰库正升温。", U"开车到西港北场装上机组。",
                         U"四十八秒内经坡口送达。"};
    case 9:
        return en ? Note{U"See Tong", U"Fish saved. Earned 80.", U"Only one repair grant.",
                         U"Choose a plan with Tong."}
                  : Note{U"回冰室", U"冷库已接上机组，运费八十。", U"只剩一笔改线款可用。",
                         U"去冰室找阿棠商量用途。"};
    case 10:
        if (ending == 1)
            return en ? Note{U"File plan", U"Fund a separate pier line.", U"Hai needs the signed form.",
                             U"Return to the warehouse."}
                      : Note{U"交给海叔", U"已选码头独立供电方案。", U"海叔拿到签单才能开工。",
                             U"回仓库把签单交给海叔。"};
        return en ? Note{U"File plan", U"Fund a market generator.", U"File the signed order.",
                         U"Return to the east meter."}
                  : Note{U"冷库签单", U"已选冷库自备机组方案。", U"把签单留在冷库的收件箱。",
                         U"回北角电表旁交件。"};
    default:
        if (ending == 1)
            return en ? Note{U"Pier line", U"Line work starts at dawn.", U"Hai covered garage fees.",
                             U"All repairs are free."}
                      : Note{U"独立供电", U"今晚海叔值守，明早拉专线。", U"海叔为你办了维修证。",
                             U"修车和抢修从此免费。"};
        return en ? Note{U"Co-op", U"The market owns the unit.", U"Fishers share the fares.",
                         U"Earn 18 extra per ride."}
                  : Note{U"渔市互助", U"冷库自备电源，渡轮复航。", U"鱼市把接送生意交给了你。",
                         U"每趟载客额外收入十八。"};
    }
}
inline Note routeNote(int route, bool en) {
    switch (route) {
    case TaxiRun:
        return en ? Note{U"Taxi", U"Stop at the taxi rank.", U"Pick up a passenger.",
                         U"Stop at the pin in 43s."}
                  : Note{U"载客", U"在站点停稳，接上乘客。", U"四十三秒内在终点停稳。",
                         U"送达越快，收入越高。"};
    case Freight:
        return en ? Note{U"Freight", U"Load up at the west depot.", U"Pass both checkpoints.",
                         U"Stop east within 55s."}
                  : Note{U"西港货运", U"开车在西港货场停稳装货。", U"依次过两站，再到终点停稳。",
                         U"限时五十五秒，碰撞扣钱。"};
    case Vinyl:
        return en ? Note{U"Records", U"Six records are missing.", U"Discs 1 and 3 add music.",
                         U"Collect them on foot."}
                  : Note{U"唱片", U"六张黑胶唱片散落各区。", U"第一张和第三张解锁新曲。",
                         U"下车拾取，集齐奖一百。"};
    case Circuit:
        return en ? Note{U"Time trial", U"Start at the south gate.", U"Race past all three gates.",
                         U"Return in 38 seconds."}
                  : Note{U"南港竞速", U"在南港白线发车。", U"依次通过三座检查门。",
                         U"三十八秒内回到起点。"};
    case Workshop:
        return en ? Note{U"Garage", U"Bring your damaged car.", U"Repairs cost up to 12.",
                         U"Avoid the fire."}
                  : Note{U"修车厂", U"受损车辆可开到车棚维修。", U"起火时停车下车躲开。",
                         U"待爆炸后靠近残骸抢修。"};
    case Parcel:
        return en ? Note{U"Courier", U"Collect at the warehouse.", U"Deliver to South St.",
                         U"Earn 40 per parcel."}
                  : Note{U"跑腿送件", U"步行到仓库一楼取件。", U"把包裹送到南街旧铺。",
                         U"每单四十，可重复接单。"};
    case Medic:
        return en ? Note{U"Rescue", U"Start at the east clinic.", U"Stop to pick up a patient.",
                         U"Return safely within 65s."}
                  : Note{U"急救转送", U"开车到东区诊所接单。", U"到标记处停稳接上伤员。",
                         U"六十五秒内平稳送回诊所。"};
    case Salvage:
        return en ? Note{U"Lost mail", U"Dive by the yellow ladder.", U"Get mail from 3 buoys.",
                         U"Climb back for 75."}
                  : Note{U"海上打捞", U"在三号码头黄梯旁下水。", U"按顺序取回三份漂流邮件。",
                         U"爬梯上岸领七十五。"};
    case Bicycle:
        return en ? Note{U"Roadster", U"Find the bike by the cafe.", U"X shifts at rest. B brakes.",
                         U"X hops at speed. Y rings."}
                  : Note{U"街口单车", U"冰室街口有辆红色单车。", U"停车按闪电换挡。",
                         U"骑起来按跳跃键抬车。"};
    case PaperTrail:
        return en ? Note{U"Missing seal", U"A seal is missing.", U"The tug is about to leave.",
                         U"Meet the West Pier foreman."}
                  : Note{U"西港失印", U"拖船快开了，货印却不见了。", U"工头在西港货场入口等人。",
                         U"到西港下车，找工头问清楚。"};
    case Minibus:
        return en ? Note{U"Green minibus", U"Take the bus to the pin.", U"Start. Stop at all 5 bays.",
                         U"75s. Smooth ride adds 35."}
                  : Note{U"街市至西堤", U"上绿顶小巴，到首站开班。", U"限时75秒，五站都要停稳。",
                         U"平稳驾驶加35，下一班折返。"};
    case Inspection:
        return en ? Note{U"Car check", U"Bring 8 models to garage.", U"Follow pin to unchecked",
                         U"cars. Final bonus 160."}
                  : Note{U"车行验车", U"把八种车型分别开到车棚。", U"每种验一次，免费整修。",
                         U"最后一辆奖励一百六十。"};
    default:
        return caseNote(8, 0, en);
    }
}
// Keep the instructions in step with the live encounter, including a chase
// triggered before the player has checked the signature.
inline Note actionNote(const World &w, int route, bool en) {
    if (route == Bicycle && w.bike.riding)
        return en ? Note{U"West Pier", U"Ride west to the foreman.", U"Hold down to walk back.",
                         U"Brake before getting off."}
                  : Note{U"骑往西港", U"工头在西港货运码头等人。", U"按住后退，双脚撑地挪车。",
                         U"到埗先刹停，再下车搭话。"};
    if (route == PaperTrail) {
        switch (w.trail.phase) {
        case World::Search:
            return en ? Note{U"Tug log", U"The seal is missing.", U"Take the lane by the shed.",
                             U"Read the tug log."}
                      : Note{U"查拖船", U"货印不见了，先查哪艘船。", U"西仓外墙边有条窄道。",
                             U"沿窄道走，翻查拖船记录。"};
        case World::Sneak:
            return en ? Note{U"Slip inside", U"Go round the north end.", U"Wait behind the crates.",
                             U"Check the crate on foot."}
                      : Note{U"潜入西仓", U"绕到北面，借木箱挡住视线。", U"等看守背过身，别跑。",
                             U"慢走到卷闸前，查货箱签名。"};
        case World::Chase:
            return en ? Note{U"Give chase", U"He is making a run for it.", U"Cut across to intercept.",
                             U"Get close on foot."}
                      : Note{U"截住偷印人", U"他带着货印往外跑了。", U"看准金色标记，抄近路截他。",
                             U"靠近时下车，徒步追上去。"};
        case World::Fight:
            return en ? Note{U"Get the seal", U"Face him at close range.", U"Step back as he winds up.",
                             U"Land three punches."}
                      : Note{U"夺回货印", U"他一抬手就往后退半步。", U"等他挥空，再贴近还手。",
                             U"面对他，打中三拳夺回货印。"};
        case World::Return:
            return en ? Note{U"Return the seal", U"The seal is safe.", U"Go back to the west pier.",
                             U"Hand it to the foreman."}
                      : Note{U"物归原主", U"货印到手了，别再追。", U"工头还在西港货场入口。",
                             U"回去把货印当面交给他。"};
        default:
            break;
        }
    }
    Note note = routeNote(route, en);
    if (w.job == TaxiRun)
        note.next = w.leg ? (en ? U"Stop at the drop-off." : U"开到终点，停稳让乘客下车。")
                          : (en ? U"Wait for the passenger." : U"先停稳，等乘客上车。");
    else if (w.job == Medic)
        note.next = w.leg ? (en ? U"Return to the clinic." : U"平稳驾驶，送伤员回诊所。")
                          : (en ? U"Stop to take the patient." : U"赶到标记处，停稳接伤员。");
    else if (w.job == Freight)
        note.next = w.leg < 2 ? (en ? U"Pass the next checkpoint." : U"跟着金色箭头开过下一站。")
                              : (en ? U"Stop to unload." : U"到金色标记处停稳卸货。");
    else if (w.job == Generator)
        note.next = w.leg ? (en ? U"Stop at the cold store." : U"到冷库门口停稳交货。")
                          : (en ? U"Pass the hill gate." : U"先开过坡口检查站。");
    else if (w.job == Minibus)
        note.next = w.leg == lastStop
                        ? (en ? U"Stop at the terminus." : U"到总站停稳，等乘客下车。")
                        : (en ? U"Brake inside the marked bay." : U"开进站位，刹停等乘客上落。");
    else if (route == Salvage && w.move == Move::Swim)
        note.next = w.buoy < 3 ? (en ? U"Swim to the next buoy." : U"游到下一个浮标，捞起邮件。")
                               : (en ? U"Climb the yellow ladder." : U"三份收齐，游回黄梯上岸。");
    return note;
}
} // namespace tide
