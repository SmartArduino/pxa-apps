// One spoken line per camera cue in story.hpp. The offline voice renderer
// reads the same text. Keep each caption within the 15-cell safe area.
struct CantoneseLine {
    Speaker speaker;
    std::u32string_view text;
};
inline constexpr CantoneseLine cantonese[] = {
    // Ice house
    {Tong, U"阿遠，杯奶茶就嚟變凍飲喇。"},
    {Yuan, U"唔該幫我轉外賣，我趕尾班船！"},
    {Tong, U"唔使跑喇，三號碼頭停咗航。"},
    {Yuan, U"弊喇，阿媽仲等緊我開飯。"},
    {Tong, U"碼頭盞燈又熄咗。你問吓海叔。"},
    {Tong, U"張飛留返，我幫你打返屋企。"},
    // Foreman
    {Hai, U"小心跣！啱啱先落完冰。"},
    {Yuan, U"海叔，又燒咗條保險絲？"},
    {Hai, U"今個禮拜第三條喇。聞到未？"},
    {Yuan, U"明明有陣燒焦味，仲話受潮？"},
    {Hai, U"尋晚嗰通電話，我錄低咗。"},
    {Hai, U"盒帶喺樓上，隔籬有廿蚊。"},
    {Hai, U"去林伯度配返條原裝嘅。"},
    // Cassette
    {Dispatch, U"七號條臨時線，借到天光咋。"},
    {Dispatch, U"西環車隊，轉九三台，收到請覆。"},
    {Yuan, U"海叔，你借咗電畀邊個啫？"},
    // Radio shop
    {Lin, U"海叔又叫你嚟買保險絲？"},
    {Yuan, U"係囉。樓上部機仲得唔得？"},
    {Lin, U"靈過我對耳！想聽邊個台？"},
    {Yuan, U"西環車隊，九三台。"},
    {Lin, U"慢慢扭，過一格就得返沙沙聲。"},
    // Tuning
    {Yuan, U"九三……粒掣咁鬆嘅？"},
    // Lamp
    {Yuan, U"拆咗條臨時線，盞燈光返喇！"},
    {Yuan, U"七號鉛封？西環貨場個印喎。"},
    // Waybill
    {Yuan, U"原來係北角間凍房借電。"},
    {Yuan, U"海叔簽嘅。寫明借一晚咋喎。"},
    {Yuan, U"車牌嗰格，點解冇填嘅？"},
    {Yuan, U"都係去凍房睇吓先。"},
    // Cold store
    {Yuan, U"個錶停咗，門罅仲滴緊水。"},
    {Yuan, U"架車根本冇送過部機嚟。"},
    {Yuan, U"喂，西環車隊？部機我自己嚟攞。"},
    {Dispatch, U"北場，報七號，唔好行海旁。"},
    {Yuan, U"收到，我行上面條斜路。"},
    // Two quotes
    {Tong, U"好彩你快手，魚檔肯收貨喇。"},
    {Yuan, U"車隊話，部機尋晚就有得攞。"},
    {Tong, U"海叔認咗，佢剔咗自取。"},
    {Yuan, U"唔怪得冇填車牌。"},
    {Tong, U"聽朝就要還機，冇錢再租喇。"},
    {Yuan, U"錢攞去拉線，聽日啲魚點算？"},
    {Tong, U"借住隔籬個冰櫃，聽日入少啲貨。"},
    {Tong, U"買咗部機，碼頭就要輪更睇住。"},
    {Yuan, U"兩張報價單，攤開對吓先。"},
    // Pier account
    {Yuan, U"海叔，下次睇清楚至好簽。"},
    {Hai, U"嗰陣我托住嚿冰，成手水。"},
    {Hai, U"係我剔錯，張單畀返我。"},
    // Market account
    {Yuan, U"機號啱喇。張單入信箱？"},
    {Dispatch, U"啱，記住留返張底單。"},
    // Pier ending
    {Hai, U"聽朝拉線，今晚我睇到收船。"},
    {Hai, U"架車有事，揸嚟我幫你整。"},
    {Tong, U"阿遠，你張船飛我留起咗，窗口位"},
    // Market ending
    {Yuan, U"粉紅色嗰張，我收好咗。"},
    {Dispatch, U"魚欄包你架車，每轉加十八蚊。"},
    {Tong, U"快啲上船！你阿媽留咗湯畀你。"},
    // Radio call
    {Dispatch, U"九三收到。咪住！唔好開掣！"},
    {Yuan, U"我喺林伯間舖。七號出咩事？"},
    {Dispatch, U"凍機一開就跳掣，截咗條線先。"},
    {Yuan, U"明，截咗臨時線先換保險絲。"},
    // Collection slip
    {Yuan, U"張單你簽㗎喎。咁架車呢？"},
    {Hai, U"睇吓最底，我剔咗邊格？"},
    {Yuan, U"自取？你以為人哋送埋嚟？"},
    {Hai, U"咪係囉，我等車，車隊等我。"},
};
static_assert(std::size(cantonese) == std::size(script));
static_assert([] {
    for (std::size_t i = 0; i < std::size(script); ++i) {
        if (cantonese[i].speaker != script[i].speaker || cantonese[i].text.empty() ||
            cantonese[i].text.size() > 15)
            return false;
    }
    return true;
}(), "Check Cantonese speaker order and subtitle lengths");
