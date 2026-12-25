#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace tide::shift {
using Text = std::u32string_view;
struct Words {
    const char32_t *yue, *zh, *en;
    Text get(bool english, bool mandarin) const { return english ? en : mandarin ? zh : yue; }
};
#include "generated/night_lines.inc"
#include "generated/shift_voice.inc"
static_assert(std::size(voiceMs) == std::size(cues));
static_assert(std::size(mouthStart) == std::size(cues) + 1);
static_assert(mouthStart[std::size(cues)] == std::size(mouthData));

enum Set : uint8_t { Home, Depot, Cafe, Quay, Lane, Clinic, Stall, Office, Boat, Deck, Bus };
enum Node : uint8_t {
    Key,
    Shift,
    Horn,
    Twin,
    Wing,
    Follow,
    Daughter,
    Meals,
    Table,
    WalkKin,
    Escort,
    Umbrella,
    Egg,
    Tail,
    Serial,
    Offer,
    Call,
    Pay,
    Record,
    Tow,
    Match,
    Promise,
    Read,
    Closing,
    Visit,
    Accounts,
    Tape,
    Correct,
    Broadcast,
    Fish,
    Dinner,
    Stools,
    Radio,
    Knock,
    Light,
    Cabin,
    Receipt,
    Phone,
    Crew,
    Launch,
    Lamp,
    Upper,
    Ashore,
    Below,
    Return,
    Stretcher,
    Brothers,
    Slippers,
    Debt,
    Meeting,
    Admit,
    Number,
    Amend,
    Last,
    Fare,
    Rope,
    Van,
    Soup,
    Order,
    Free,
    Toy,
    Seal,
    Wedding,
    Roof,
    Vinyl,
    Sorry,
    // Append beats to preserve the numeric IDs in existing saves.
    HaiRun,
    KamRun,
    CheungRun,
    Count
};
inline constexpr int sideEnd = Sorry + 1;
static_assert(Toy == 60 && Sorry == 65 && Count < 128);
enum Flag : uint32_t {
    HelpWing = 1,
    Kin = 2,
    Wages = 4,
    Recorded = 8,
    Signed = 16,
    Hospital = 32,
    Ling = 64,
    Lian = 128,
    Waited = 256,
    Tug = 512,
    Stayed = 1024,
    Local = 2048,
    Retracted = 4096,
    Account = 8192,
    Checked = 16384,
    Aboard = 32768,
    HelpWai = 65536,
    Shortcut = 131072,
    Side = 262144
};
struct Beat {
    float x, z;
    Set set;
    Line first, last;
    Text zh, en;
    int minute;
    bool travel;
};
inline constexpr Beat beats[] = {
    {-31.5f, 10.83f, Home, qA13_01, qA13_02, U"取钥匙", U"Get key", 1250, true},
    {24.88f, 18.48f, Depot, q01_01, q01_03, U"车场交班", U"Depot", 1265, true},
    {-51, 32, Depot, q01_04, q01_04, U"试喇叭", U"Horn test", 1272, true},
    {-20.08f, 16.54f, Cafe, q01_05, q01_08, U"冰室等客", U"Cafe", 1278, true},
    {-53, 33, Quay, q02_01, q02_05, U"救荣伯", U"Help Wing", 1282, true},
    {41, 32.2f, Depot, Silent, Silent, U"追右尾灯", U"Tail bus", 1282, true},
    {112.74f, -46.5f, Clinic, q02_06, q02_08, U"去医院", U"Hospital", 540, true},
    {-27.55f, 26.85f, Lane, q03_01, q03_03, U"送叉烧饭", U"Meals", 690, true},
    {-26.91f, 15.87f, Cafe, q03_04, q03_11, U"核对饭单", U"Meal tabs", 705, true},
    {-19, 25, Lane, q03_12, q03_14, U"陪阿健", U"Walk Kin", 720, true},
    {-38, 29.8f, Lane, Silent, Silent, U"护送回家", U"Walk home", 725, true},
    {-20.08f, 16.54f, Cafe, q04_01, q04_05, U"黑雨伞", U"Umbrellas", 1150, true},
    {-19.85f, 21.7f, Stall, q04_06, q04_09, U"帮细威", U"Help Wai", 1154, true},
    {42, 34.2f, Depot, q05_01, q05_07, U"查坏尾灯", U"Tail lamp", 1180, true},
    {11.5f, -37.2f, Office, q06_01, q06_04, U"核机身号", U"Serial no", 1205, true},
    {19.42f, 21.0f, Depot, q06_05, q06_13, U"见炳叔", U"See Bing", 1230, true},
    {-26.91f, 15.87f, Cafe, q07_01, q07_05, U"接电话", U"Call", 1110, true},
    {13, 25.91f, Stall, Silent, Silent, U"领取实薪", U"Get wages", 1140, true},
    {19.42f, 21.0f, Depot, q07_06, q07_08, U"录下谈话", U"Record", 1140, true},
    {37, 33, Depot, q07_09, q07_09, U"接应阿锋", U"Find Fung", 1180, true},
    {-53, 33, Depot, q07_10, q07_10, U"拦拖车", U"Stop tow", 1230, true},
    {-26.91f, 15.87f, Cafe, Silent, Silent, U"交回声明", U"Statement", 1233, true},
    {-26.91f, 15.87f, Cafe, Silent, Silent, U"核实声明", U"Read it", 1234, false},
    {-26.91f, 15.87f, Cafe, q07_11, q07_13, U"第七份饭", U"Last meal", 1240, false},
    {112.74f, -46.5f, Clinic, qI1_01, qI1_07, U"探望荣伯", U"See Wing", 1250, true},
    {13, 25.91f, Stall, qI3_01, qI3_04, U"陪娟对账", U"Meal debt", 1250, true},
    {11.5f, -37.2f, Office, qI2_01, qI2_10, U"听调度带", U"Play tape", 940, true},
    {11.5f, -37.2f, Office, qI2_11, qI2_14, U"更正记录", U"Correct", 946, false},
    {11.5f, -37.2f, Office, qI2_15, qI2_17, U"公开录音", U"Broadcast", 946, false},
    {13, 25.91f, Stall, Silent, Silent, U"接阿莲", U"Find Lian", 980, true},
    {-19.85f, 21.7f, Stall, Silent, Silent, U"送鱼到档", U"Fish run", 996, true},
    {-4, 25.91f, Stall, q08_01, q08_03, U"守住夜档", U"Food stall", 1120, true},
    {-16, 53, Quay, q09_01, q09_04, U"见琴姐", U"Meet Kam", 1135, true},
    {-4.4f, 66.5f, Boat, q09_05, q09_05, U"听敲舱声", U"Knocking", 1144, true},
    {-4.4f, 66.5f, Boat, Silent, Silent, U"点灯等船", U"Work lamp", 1153, true},
    {-4.4f, 66.5f, Boat, Silent, Silent, U"开暗门", U"Side hatch", 1147, true},
    {-16, 55, Quay, q09_06, q09_11, U"接祥叔", U"See Cheung", 1164, true},
    {-26.91f, 15.87f, Cafe, q10_01, q10_10, U"打给家里", U"Call home", 1180, true},
    {-23.9f, 37.2f, Quay, q11_01, q11_03, U"追问添哥", U"Ask Tim", 1210, true},
    {-4.4f, 66.5f, Quay, Silent, Silent, U"选船出海", U"Find boat", 1250, true},
    {-9.1f, 40.82f, Quay, Silent, Silent, U"开工作灯", U"Work lamp", 1255, true},
    {19, 106, Deck, Silent, Silent, U"开上层闸", U"Upper deck", 1300, true},
    {-16, 54, Quay, q12_05, q12_06, U"送四人回", U"Land four", 1310, true},
    {19, 106, Deck, q12_01, q12_04d, U"开下层舱", U"Open hatch", 1305, true},
    {19, 106, Deck, q12_07, q12_12, U"再返浮仓", U"Go back", 1320, true},
    {-15, 46, Quay, q13_01, q13_03, U"护送担架", U"Stretcher", 1334, true},
    {-15, 46, Quay, q13_04, q13_06b, U"两兄弟", U"Brothers", 1336, false},
    {-15, 46, Quay, q13_07, q13_09, U"借拖鞋", U"Slippers", 1342, false},
    {-26.91f, 15.87f, Cafe, q13_10, q13_12, U"背面船钱", U"Boat debt", 40, true},
    {-26.91f, 15.87f, Cafe, Silent, Silent, U"安排夜班", U"Night rota", 50, true},
    {-26.91f, 15.87f, Cafe, q13_13, q13_15, U"补录口供", U"Testimony", 55, false},
    {-26.91f, 15.87f, Cafe, q13_16, q13_18, U"少一个八", U"Last digit", 60, false},
    {-26.91f, 15.87f, Cafe, q13_19, q13_20, U"交回钥匙", U"Give keys", 65, false},
    {24.88f, 18.48f, Bus, q14_01, q14_03, U"开早班", U"Day shift", 370, true},
    {-53, 33, Bus, qE1_01, qE1_07, U"尾站开门", U"Last stop", 400, true},
    {-15, 46, Quay, qE2_01, qE2_03, U"松开红绳", U"Red rope", 400, true},
    {-26.91f, 15.87f, Cafe, qE3_01, qE3_02, U"自己的车", U"Own van", 400, true},
    {-31.5f, 10.83f, Home, qC0_01, qC0_03, U"回家喝汤", U"Home", 1260, true},
    {-31.5f, 10.83f, Home, qC1_01, qC1_03, U"还有空位", U"Room left", 420, false},
    {0, 0, Home, Silent, Silent, U"", U"", 0, false},
    {29, 26, Lane, qS1_01, qS1_03, U"再按一下", U"Toy taxi", 680, true},
    {13, 25.91f, Stall, qS2_01, qS2_03, U"旧印", U"Old stamp", 760, true},
    {-16, 53, Quay, qS3_01, qS3_04, U"花车", U"Wedding", 830, true},
    {-39.6f, 46.7f, Home, qS4_01, qS4_02, U"留门", U"Roof key", 980, true},
    {11.5f, -37.2f, Office, qS5_01, qS5_04, U"旧唱片", U"Old song", 1020, true},
    {-4, 25.91f, Stall, qS6_01, qS6_04, U"少一个", U"One short", 1090, true},
    {-4.4f, 66.5f, Boat, qW1_01, qW1_03, U"回船上", U"Board", 1272, true},
    {-4.4f, 66.5f, Boat, qW2_01, qW2_03, U"回船上", U"Board", 1272, true},
    {-4.4f, 66.5f, Boat, qW3_01, qW3_03, U"回船上", U"Board", 1272, true},
};
static_assert(sizeof beats / sizeof *beats == Count);
struct Choice {
    Text zh, en;
};
struct Night {
    Node node = Key;
    uint32_t flags = 0;
    bool showing = false, picking = false, voiced = false;
    int cursor = 0, line = 0;
    float time = 0, run = 0;
    const Beat &beat() const { return beats[node]; }
    bool has(uint32_t bit) const { return (flags & bit) != 0; }
    int helpers() const { return int(has(Kin)) + int(has(Wages)) + int(has(Lian)); }
    bool organised() const { return helpers() >= 2 && has(Ling); }
    int outcome() const {
        return has(Signed) && !has(Retracted) ? 3 : organised() && has(Local) ? 1 : 2;
    }
    bool underway() const { return node >= HaiRun && node <= CheungRun; }
    Node pilot() const { return has(Shortcut) ? CheungRun : has(Tug) ? KamRun : HaiRun; }
    int saved() const {
        if (underway() || node < Upper || (node == Upper && !showing))
            return 0;
        return node <= Return ? 4 : 6;
    }
    static constexpr float knocks = 3.07f, knockInterval = .31f;
    bool firstLift() const { return line == q12_01 || line == q12_07; }
    bool secondLift() const { return line == q12_04c || line == q12_11; }
    bool withKei() const {
        return (node == Below && line >= q12_04b) || (node == Return && line >= q12_10);
    }
    bool sheltered() const {
        if (!showing)
            return false;
        const auto set = beat().set;
        return (set == Home && node != Roof) || (set == Cafe && node != Twin && node != Umbrella) ||
               set == Office || set == Clinic || node == Offer || node == Record;
    }
    int weather() const {
        if (underway())
            return 3;
        if (node >= Stools && node <= Amend)
            return (node >= Knock && node <= Slippers) ? 3 : 2;
        if (node >= Shift && node <= Daughter)
            return 1;
        if (node >= Umbrella && node <= Closing)
            return 2;
        return 0;
    }
    int choices() const {
        switch (node) {
        case Twin:
        case Table:
        case Umbrella:
        case Call:
        case Read:
        case Tape:
        case Fish:
        case Knock:
        case Upper:
        case Meeting:
        case Number: return 2;
        case Promise:
        case Order: return 3;
        case Launch: return has(Waited) ? 3 : 2;
        default: return 0;
        }
    }
    Choice option(int i) const {
        switch (node) {
        case Twin:
            return i ? Choice{U"追坏尾灯的小巴", U"Follow the unlit bus"}
                     : Choice{U"先去西堤救荣伯", U"Help Wing at West Quay"};
        case Table:
            return i ? Choice{U"让街坊留意巷口", U"Ask the stalls to watch"}
                     : Choice{U"陪阿健走后巷", U"Walk Kin home"};
        case Umbrella:
            return i ? Choice{U"先去追查假车", U"Look for the bus"}
                     : Choice{U"给细威留份饭", U"Save Wai a meal"};
        case Call:
            return i ? Choice{U"带录音机去车行", U"Take a recorder to Bing"}
                     : Choice{U"陪娟姐领六份工钱", U"Collect all six wages"};
        case Promise:
            return i == 2 ? Choice{U"先看换车声明", U"Read the van offer"}
                   : i    ? Choice{U"退回声明去对账", U"Decline and check wages"}
                          : Choice{U"谢绝换车去医院", U"Decline and visit Wing"};
        case Read:
            return i ? Choice{U"签字借车", U"Sign for the van"}
                     : Choice{U"不签，回去再选", U"Go back unsigned"};
        case Tape:
            return i ? Choice{U"当着众人放录音", U"Play it in public"}
                     : Choice{U"私下请阿玲更正", U"Let Ling correct the log"};
        case Fish:
            return i ? Choice{U"先去大排档", U"Go to the stall"}
                     : Choice{U"陪阿莲送最后一桶", U"Help Lian with the fish"};
        case Knock:
            return i ? Choice{U"走暗门，赶接应艇", U"Use hatch and catch launch"}
                     : Choice{U"救祥叔，点灯等船", U"Help Cheung and wait"};
        case Launch:
            return i == 2 ? Choice{U"祥叔掌舵走旧浮桥", U"Cheung via old pontoon"}
                   : i    ? Choice{U"借琴姐拖轮，欠一趟", U"Kam's tug, owe one run"}
                          : Choice{U"海叔开工作艇", U"Hai's workboat"};
        case Upper:
            return i ? Choice{U"留下查下层舱", U"Stay and search below"}
                     : Choice{U"先送四人返岸", U"Take four ashore first"};
        case Meeting:
            return i             ? Choice{U"由琴姐点名派车", U"Kam picks the drivers"}
                   : organised() ? Choice{U"街坊接手夜班", U"Let neighbours run it"}
                                 : Choice{U"与琴姐谈工友轮班", U"Negotiate a shared rota"};
        case Number:
            return i ? Choice{U"坚持原话留车", U"Keep van and statement"}
                     : Choice{U"交回车匙更正口供", U"Return van and retract"};
        case Order:
            return i == 2 ? Choice{U"压回糖罐下", U"Leave it under the jar"}
                   : i    ? Choice{U"先回电话", U"Call downstairs"}
                          : Choice{U"下楼看看", U"Go downstairs"};
        default: return {};
        }
    }
    // Brief silent inserts carry information that would otherwise live only
    // in the screenplay directions. They never select the following branch.
    Choice lead() const {
        switch (node) {
        case Shift:
            return {U"西港车场，三七一。阿远接夜班。", U"West depot. Yuan takes the night shift on 371."};
        case Meals:
            return {U"翌日，替班被停。六个乘客都说没上车，冰室却收到六份夜班饭单。",
                    U"Yuan is off the rota. Six fares deny boarding. Six meals were ordered."};
        case Tail:
            return has(HelpWing) ? Choice{U"荣伯记起倒车时右灯没亮。海叔在东棚找到同牌小巴。",
                                          U"Wing remembers a dead right lamp. Hai found the twin "
                                          U"at East Yard."}
                                 : Choice{U"修理招牌下面，右灯坏了的车还在。阿锋扶了扶眼镜。",
                                          U"The bus with the broken lamp is under the repair sign. "
                                          U"Fung adjusts his "
                                          U"glasses."};
        case Serial:
            return {U"海叔留在原地报案。阿远带着尾板里那台随身听的照片去找林伯。",
                    U"Hai stays with the bus. Yuan takes Lin a photo of the player in its bumper."};
        case Offer:
            return {U"编号在报失清单上。炳叔拿出一张声明，开价是一辆客货车。",
                    U"The serial matches a theft report. Bing offers a van for a statement."};
        case Tow:
            return {U"假车被拖走了！海叔在九三台报路。抢先到西堤，保住喇叭线。",
                    U"The twin is being towed! Beat it to West Quay before they cut the horn."};
        case Tape:
            return has(Recorded) ? Choice{U"林伯收好炳叔的录音。阿棠另拿来冰室订餐带，背景里有调度声。",
                                          U"Lin keeps Bing's tape. A separate cafe order tape caught "
                                          U"the dispatcher."}
                                 : Choice{U"阿棠交出冰室订餐带的完整副本。听听背景里的调度声。",
                                          U"Tong brings a copy of the cafe order tape. Listen to the "
                                          U"radio behind it."};
        case Stools:
            return {U"十天后，夜档试业。添哥的人要收凳钱，连小孩也不放过。",
                    U"Ten days later. Tim's men charge for seats at the night stall. Even the kids."};
        case Receipt:
            return {U"电池盖里夹着船簿底页。撞车那晚，炳记租了顺景号。",
                    U"A boat receipt under the battery cover. Bing hired Shun King that night."};
        case Phone:
            if (has(HelpWai))
                return {U"上次留饭的位子还空着。听说阿乐上了顺景号，细威先打给家里。",
                        U"The seat Tong saved is empty. Lok boarded Shun King. Wai calls home."};
            return {U"祥叔说，黄昏看见阿乐上了顺景号。细威拿起电话。",
                    U"Cheung saw Lok board Shun King at dusk. Wai reaches for the phone."};
        case Crew:
            return {U"顺景送人去浮仓。添哥拿出工资册，上面没有阿乐。",
                    U"Shun King took workers offshore. Lok isn't on Tim's payroll."};
        case Stretcher:
            if (time < 2.2f)
                return {U"码头。六人上岸。", U"Back at the pier. All six ashore."};
            return {U"阿基把湿透的工单递给细威。", U"Kei passes the wet time sheet to Wai."};
        case Last:
            return {U"工单、船簿和派船单已经交查。清晨，三七一重新开班。",
                    U"The records are in. At dawn, 371 goes back into service."};
        case Soup:
            return {U"一个月后，九龙。阿远这次带了钥匙。厨房里还有一碗汤。",
                    U"A month later, Kowloon. Yuan has his key. Soup is still warm."};
        default: return {};
        }
    }
    Choice orderNote() const {
        if (outcome() == 1)
            return {U"背面写着「先试一趟，别签长约」。终点还是空的。",
                    U"Try one run. No long contract. Destination left blank."};
        if (outcome() == 2)
            return has(Tug) ? Choice{U"琴姐的印。价钱没填，只写了「这单另算」。",
                                     U"Kam's stamp. No price. This run is separate."}
                            : Choice{U"琴姐的印。价钱和终点都没填。",
                                     U"Kam's stamp. No fare. No destination."};
        return {U"电话号码抄了两遍。第一遍少了最后那个八。",
                U"The number is written twice. The first one lacks the final eight."};
    }
    Choice insert() const {
        switch (node) {
        case Follow:
            return {U"右灯没亮。车拐进了挂着修理招牌的东棚。救护车已到西堤。",
                    U"Right lamp out. East Yard, by the repair sign. Ambulance at West Quay."};
        case Escort: return {U"电话响了一声。阿健到家了。", U"One ring. Kin made it home."};
        case Match:
            return {U"真车一按两响，假车只响一下。两辆车的车架号已交查。",
                    U"Two beeps, then one. Both chassis numbers have been filed."};
        case Pay:
            return {U"六个信封，照工时发薪。娟姐签了自己的那份。",
                    U"Six envelopes. Kuen signs for her own wages."};
        case Promise:
            return {U"九点之前，只够去一个地方。炳叔拿旧客货车换一句口供。",
                    U"One stop before nine. Bing offers a van in exchange for a statement."};
        case Read:
            return {U"本人亲眼看见陈锋自行从钥匙柜取走那辆退役小巴的钥匙。",
                    U"I saw Chan Fung take the retired minibus key from the cabinet himself."};
        case Fish:
            return {U"红桶还有一条鱼。阿莲要送完才有空跟船。",
                    U"One fish left. Lian can crew once it is delivered."};
        case Dinner: return {U"阿莲抹干双手，把名字填上了。", U"Lian dries her hands and signs up."};
        case Light:
            if (time < 3.1f)
                return {U"点亮船尾灯，给小艇指路。", U"Light the stern lamp to guide the launch in."};
            return {U"祥叔带上收音机，留下等船。", U"Cheung has his radio. You wait for the next boat."};
        case Cabin:
            if (time < 3.1f)
                return {U"接应艇快开了。暗门后面有人！",
                        U"The launch is leaving. Someone is behind the hatch!"};
            return {U"祥叔带上收音机，赶上接应艇。", U"Cheung grabs the radio and catches the launch."};
        case Launch:
            return {U"浮仓缺人。船要有人掌舵，谁送你过去？",
                    U"People trapped offshore. Who stays at the helm?"};
        case Lamp:
            return {U"码头停电。海叔指路，工作灯照亮了黄梯。",
                    U"Power out. Hai guides you. The work lamp reveals a ladder."};
        case Upper:
            if (time < knocks && !picking)
                return {U"上层四人已上艇。墙上却有六个工衣袋。",
                        U"Four aboard. Six kit bags on the wall."};
            return {U"脚下传来三下敲击。", U"Three knocks from below."};
        case Meeting:
            return organised()
                       ? Choice{U"六人都已送医。工单已交查。点货、跟船、排班都有人了。",
                                U"Six safe. Records filed. Workers and Ling can cover all three jobs."}
                       : Choice{U"六人都已送医。工单已交查。人手不足，可争取自行轮班。",
                                U"Six safe. Records filed. Short of crew. Negotiate your shifts."};
        default: return {};
        }
    }
    const Cue &cue() const { return cues[line]; }
    // The missing-horn insert precedes Fung mimicking the horn.
    float voiceDelay() const { return node == Match && line ? 1.05f : 0.f; }
    float mouth() const {
        float elapsed = time - voiceDelay();
        if (!voiced || !line || picking || elapsed < 0 || elapsed * 1000 >= voiceMs[line])
            return 0;
        auto sample = [&](int i) {
            unsigned b = mouthStart[line] + unsigned(i) / 2;
            return b < mouthStart[line+1] ? (mouthData[b] >> (4 * (i & 1))) & 15 : 0;
        };
        float t = elapsed * 16;
        int i = int(t);
        return (sample(i) + (sample(i+1) - sample(i)) * (t-i)) * (.012f / 15.f);
    }
    float duration() const {
        if (!line)
            return node == Shift ? 2.95f : 5.6f;
        // Leave a response beat after the recording. Physical actions still
        // need their full window even when the line is a single word.
        float spoken = voiced ? voiceMs[line] * .001f + .19f : 0.f;
        if (node == Match && voiced)
            return std::max(4.36f, spoken + voiceDelay());
        if (firstLift() || secondLift())
            return std::max(3.85f, spoken);
        if (line == q12_04a || line == q12_09 || line == q03_01)
            return std::max(3.55f, spoken);
        if (voiced)
            return std::max({1.32f, spoken, .48f + .056f * Text(cue().text.en).size(),
                             .48f + .12f * Text(cue().text.zh).size()});
        return std::clamp(
            1.06f + std::max(Text(cue().text.yue).size() * .178f, Text(cue().text.en).size() * .059f),
            2.25f, 6.6f);
    }
    float fraction() const { return std::min(time / duration(), 1.f); }
    void enter(Node n, bool play = false) {
        node = n;
        line = beat().first;
        showing = play || !beat().travel;
        picking = false;
        cursor = 0;
        run = time = 0;
        if (n == Free)
            showing = false;
        if (n == Match && has(Checked))
            line = Silent;
        if (showing && !lead().zh.empty())
            line = Silent;
    }
    void finish(int i, bool generator) {
        Node next = Node(node + 1);
        switch (node) {
        case Twin:
            next = i ? Follow : Wing;
            if (!i)
                flags |= HelpWing;
            break;
        case Wing:
        case Daughter: next = Meals; break;
        case Table:
            if (i)
                next = Umbrella;
            break;
        case Escort: flags |= Kin; break;
        case Umbrella:
            if (i)
                next = Tail;
            else
                flags |= HelpWai;
            break;
        case Call: next = i ? Record : Pay; break;
        case Pay:
            flags |= Wages;
            next = Tow;
            break;
        case Record: flags |= Recorded; break;
        case Promise:
            if (i != 2) {
                flags |= i ? Account : Hospital;
                next = Closing;
            }
            break;
        case Read:
            if (i)
                flags |= Signed;
            else {
                enter(Promise, true);
                return;
            }
            break;
        case Closing: next = has(Hospital) ? Visit : has(Account) ? Accounts : Tape; break;
        case Visit: next = Tape; break;
        case Accounts: flags |= Wages; break;
        case Tape:
            next = i ? Broadcast : Correct;
            if (!i)
                flags |= Ling;
            break;
        case Correct: next = Fish; break;
        case Fish:
            if (i)
                next = Stools;
            break;
        case Dinner: flags |= Lian; break;
        case Knock:
            next = i ? Cabin : Light;
            if (!i)
                flags |= Waited;
            break;
        case Light: next = Receipt; break;
        case Launch:
            if (i == 1)
                flags |= Tug;
            if (i == 2)
                flags |= Shortcut;
            if (!generator) {
                enter(pilot(), true); // Already at the boarding ladder.
                return;
            }
            next = Lamp;
            break;
        case Lamp: next = pilot(); break;
        case HaiRun:
        case KamRun:
        case CheungRun: next = Upper; break;
        case Upper:
            if (i) {
                flags |= Stayed;
                next = Below;
            }
            break;
        case Ashore: next = Return; break;
        case Below: next = Stretcher; break;
        case Slippers: next = has(Tug) ? Debt : Meeting; break;
        case Debt: enter(Meeting, true); return;
        case Meeting:
            if (!i)
                flags |= Local;
            next = !has(Hospital) ? Admit : has(Signed) ? Number : Last;
            break;
        case Admit: next = has(Signed) ? Number : Last; break;
        case Number:
            if (i)
                next = Last;
            else
                flags |= Retracted;
            break;
        case Last: next = outcome() == 1 ? Fare : outcome() == 2 ? Rope : Van; break;
        case Fare:
        case Rope:
        case Van: next = Soup; break;
        case Order:
            flags |= uint32_t(i + 1) << 24;
            next = Free;
            break;
        default:
            if (node >= Toy && node < sideEnd) {
                flags |= Side << (node - Toy);
                next = Free;
            }
            break;
        }
        enter(next);
    }
    void tick(float dt, bool advance, bool skip, int move, bool generator) {
        if (!showing)
            return;
        if (picking) {
            cursor = (cursor + move + choices()) % choices();
            if (advance)
                finish(cursor, generator);
            return;
        }
        time += dt;
        if (node == Read && time < 2.f)
            return;
        if (!advance && !skip && time < duration())
            return;
        // Preserve the fraction of the automatic frame after a cut. Manual
        // skips always open on the first frame of the destination shot.
        float carry = advance || skip ? 0 : std::clamp(time - duration(), 0.f, .1f);
        if (!skip && !line && !lead().zh.empty()) {
            line = beat().first;
            time = carry;
            return;
        }
        if (!skip && line && line < beat().last) {
            ++line;
            time = carry;
            return;
        }
        if (choices()) {
            line = beat().last;
            picking = true;
            time = duration();
            return;
        }
        finish(0, generator);
    }
};
} // namespace tide::shift
