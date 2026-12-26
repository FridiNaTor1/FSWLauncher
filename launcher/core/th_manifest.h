#pragma once
// Full Spectrum Warrior: Ten Hammers, every release the port installs. Hashes and sizes only: the files the game itself
// reads. Not installed: programs (.xbe, .exe, .dll, the PS2's boot file and MODULES.BLT), media/ (the Xbox downloader's own
// font and pictures), debug symbols, and the battle drill films 20 to 25 of the Xbox discs (leftovers no menu lists).
// Files several releases share stand here once.
#include "install.h"
#include <array>

namespace fsw::install {
// The wave banks: the same bytes on Xbox and PC.
inline constexpr auto kThAudio = std::to_array<ManifestFile>({
    {"audio/ingame-hd.xwb", 43982336ull, "2138278825a21d0d4eb478bcf5abdf41fb53e4c83c943397b220f4d9e99ca81b"},
    {"audio/mu_AC-DVD.xwb", 53895168ull, "613364249f42d7d717cee132719e992eab14a821e4febaa6d385902c9ca4d3d4"},
    {"audio/mu_BDE-DVD.xwb", 66566144ull, "1133aca37511ee17002d3e5cca96e2de9318b9fb8fd17ff7065e73894f483e2c"},
    {"audio/mu_BDS-DVD.xwb", 65394688ull, "8e5e8813d7361b3802022ea2d1a4326eca7119c284f0506dd0a94a17eaa0a9ad"},
    {"audio/mu_BH-DVD.xwb", 62730240ull, "171e9a5a53fa82e65a73e8686381ddba4ad5946c7a86a1da4dd4c7cb8a18d9a7"},
    {"audio/mu_BR-DVD.xwb", 68343808ull, "81892f81678579f2d7d620864fa00d8357b5cf2a2f13465599bded5170ab7583"},
    {"audio/mu_HB-DVD.xwb", 64575488ull, "0f1b6ad858ad587a85634a994930054c7d315a64325d463dedecae8a3bdeb0f0"},
    {"audio/mu_MOE-DVD.xwb", 64184320ull, "b4ba9af3210fffbda2fe8176308c430b03b89da86301371bd19abc386a8a138b"},
    {"audio/mu_MOS-DVD.xwb", 65208320ull, "a36d3b0caab84199acec9e05a33846d1140ce88c580a2c16f8a7e5749ea36039"},
    {"audio/mu_OT-DVD.xwb", 80347136ull, "ed9c9b22f274375136e423b287df1cfc779c9f32a6aab84668f7264b17a2e525"},
    {"audio/mu_PA-DVD.xwb", 63178752ull, "93f944f8dfa1aee6c9aec42cf876577fe2f692a82bf1cbe79321e2370fef6c69"},
    {"audio/mu_PR-DVD.xwb", 67178496ull, "eda45fd28871e527f593e987479d8e1dc7988c68f0baeede3a79939d1a5ad687"},
    {"audio/mu_SR-DVD.xwb", 64954368ull, "e4f3dfb884e9ebb62a91f51c1ceee965f88dfe57a5d912f3c660544bff7a2c28"},
    {"audio/music-dvd.xwb", 33720320ull, "cadf8a82ff0057cb30a462c50d23aa674651b71fae92c050a231599cea0e29ad"},
    {"audio/speechChapter1-hd.xwb", 105529344ull, "d090fab822e4cb8ce5c0c2134ee929e0c3819a447cb5018ecdadba4bd2029376"},
    {"audio/speechChapter2-hd.xwb", 132216832ull, "4c014e85b85f5d5937d421c01063fb1c36e01953124ad23434efc48e8eddedb8"},
    {"audio/speechChapter3-hd.xwb", 70858752ull, "b31416cbd4334cd384f8de6d23c365ee0996186de0b4f8ecf7e39d6a3d8cc487"},
    {"audio/speechChapter4-hd.xwb", 87945216ull, "c77fa7e940e71db724fa4e083088a47d12c2a602c25d979d53387d2007b99664"},
    {"audio/speechCommon-hd.xwb", 83277824ull, "41d743c889f47f2433571b0ea2913cbc1dc62e215371d67eda2dffaabf3176be"},
});

// The same bytes on the three Xbox releases.
inline constexpr auto kThXboxCommon = std::to_array<ManifestFile>({
    {"campaigns/FSW2.cam", 10952704ull, "3f025cef004fcc1b4196c5c1bb5df192ea7db3a3f8900c587848055ec5304d53"},
    {"campaigns/FSW2_AC_MP.cam", 542720ull, "7524a2530556f2e3e72432dfd453f8c35c0a9d7f8eae81905767255975548754"},
    {"campaigns/FSW2_BD_MP.cam", 544768ull, "8387073edba15db6c7d2ba560d54ef1283fe302caa75c6574f420e08a82685fd"},
    {"campaigns/FSW2_BD_MPEnd.cam", 276480ull, "4a26736ce9f63f42d43a686afe5e0c0a47caa34f9945da10cddf93465da90e0e"},
    {"campaigns/FSW2_BH_MP.cam", 540672ull, "395bec13645085dafccfdcbc34a2e87fa24d0caccdb1991aa5d28a588098ed59"},
    {"campaigns/FSW2_MO_MP.cam", 282624ull, "a3ef3a20611a12398a56b0410caae8b8f51385d7ad28eb17b758e4d604468b11"},
    {"campaigns/FSW2_MO_MPStart.cam", 544768ull, "41580200258fd49c63f2568b70e8d6119f37012a1aa3b270cc1196740a3c307b"},
    {"campaigns/FSW2_PA_MP.cam", 286720ull, "be44037cde6257a49832d723c2501b4f711985d967b4d7bac6cfbbb3de083ce8"},
    {"campaigns/FSW2_PR_MP.cam", 542720ull, "b8017d6426d0a9f81281beef100cb537a23df9c7b6a8f588ea76851bd13589cf"},
    {"campaigns/campaigns.ini", 144ull, "81aebd35bf7e39005f648430c2d07235da6d50d1887e5e6018831501e3bc75b2"},
    {"cinematics/AC_MPartscenter.cin", 3414016ull, "6e567d8a56d04db345cc1acb666df477af0a009810f58e58c525682632dbc905"},
    {"cinematics/AC_artscenter.cin", 25131008ull, "404c1c86d71c24b06387c6078151845d6a3f0668230564bff00e04eaec35a25c"},
    {"cinematics/BD_MPbusdepot.cin", 7960576ull, "0502ae84a8689587c8e71588775f954c75a68b69ec38785b6064ac32ab3c0732"},
    {"cinematics/BD_endbusdepot.cin", 11577344ull, "ab75f930cecfb5fc0bce2f9440112a0163789c5f97b273a8fdfe8a0702fef4d6"},
    {"cinematics/BD_startbusdepot.cin", 19472384ull, "ee24999019a92349497b8ccc192817f9654c72e2249ea56aa4f6849312c53ab0"},
    {"cinematics/BH_MPoldtownbathhouse.cin", 1380352ull, "a7bce6f2caf325a4df2f79c025f5d52eace7d3d47589f9de899eb4a0f4843767"},
    {"cinematics/BH_oldtownbathhouse.cin", 18151424ull, "1e231b4ad89c4743c282e1d09e4b0883384a14a2f805b1a78040818d352e7711"},
    {"cinematics/BR_bridge.cin", 24537088ull, "a79ee50dfdcf84ef2889e538aafd9f8fddf203cebb70b09ba1cfdc033cb555ef"},
    {"cinematics/HB_houseboats.cin", 18530304ull, "5168766694464bfc20185621a1edcea957dd4e31def8784c4ce48091896d0e66"},
    {"cinematics/MO_MPmonastery.cin", 5885952ull, "693ea53a0f348e525b77bf58c6c3cc77ba2918a838e6e37ce7591f5e4f2b281a"},
    {"cinematics/MO_MPstartmonastery.cin", 1957888ull, "c199897cf2ef3167dd1901d11875d200b5fd9428afa5fcc93cd1062702c2514c"},
    {"cinematics/MO_endmonastery.cin", 17311744ull, "3a9f3ed3bcd2cc8de3f9a99849fb38c4f56fd974d4e7591f911cefcedfc3ebfa"},
    {"cinematics/OT_oldtownridealong.cin", 28155904ull, "629d239aebc72362c1779d8e89e36d5345cd2b93c49d8d6a00ead907ad4395b3"},
    {"cinematics/PA_parliament.cin", 16666624ull, "662bca51fbc27e7775c532a05588ea8587b0438196334c9a92b4b1f8ef38ddb0"},
    {"cinematics/PR_MPprojectsridealong.cin", 3823616ull, "335dc427eef5591539d544af044aa33b4544ab07c8d9d989c6d7c8e84ba1030d"},
    {"cinematics/PR_projectsridealong.cin", 23339008ull, "0509c660a4cd06e9b9331ecebc6cfc7462f3cc9606adc4c23cb35688e07f0bb3"},
    {"cinematics/SR_suburbanridealong.cin", 24211456ull, "c75c81ebb556aebf19b4e31644499cc51c429759a6d694533c73e923acd724ec"},
    {"cinematics/common.cin", 8218624ull, "a6d4fade8587d5f7bc5ba5bcd311f56af034a7dd8e6ba2dbfa5dc19973b64c69"},
    {"main.tex", 55453696ull, "ac38e3aa8efb2924075d1d7a81345c91c2741a136ddc508a41e3df3d84e5fe07"},
    {"video/attract1.bik", 20235936ull, "4cbb640164df7a11dd3f145acc4b9688402d40f17db2e280536cc3d6460aaeff"},
    {"video/attract2.bik", 24009380ull, "60211a20ae5cacbe1a3ae2b669b7803a2bf733bad53b81c32e451a386bd9fa2e"},
    {"video/battledrill_01.bik", 19380080ull, "7dcad98729c218af17d33850069996508ff28bede219cacb581c19c11fe288fc"},
    {"video/battledrill_02.bik", 20210780ull, "c33f4010c5892f8833e8f56f3f4f6268cad49b54c38bda6311d79297435823d1"},
    {"video/battledrill_03.bik", 23076140ull, "5b24adfacc06ac3e9855ddfcaeaaba42d3b47cc6a4471161fa63e3064860f550"},
    {"video/battledrill_04.bik", 20993044ull, "59580b5f66e34944de311a5879b35879684aca279d8f666360527d655e56b31e"},
    {"video/battledrill_05.bik", 16708492ull, "8f5e9d2c5d45a336301ad4f8d0bf094e257f847f8e2638077de71cb6afbc2c93"},
    {"video/battledrill_06.bik", 13395788ull, "33204bf6417b775f1706a853abd0b2c937026ab2b15e0ee82f89a8898e1170f7"},
    {"video/battledrill_07.bik", 22518140ull, "c1e55c901648d3a717968a0b5c62c038c610155ba9044c2b8a22260ec6f4a32f"},
    {"video/battledrill_08.bik", 8862808ull, "e8c5b28f3db3cecf73901f05f8cc9e2169caab1732289e27c98f9d4c2969ddb4"},
    {"video/battledrill_09.bik", 14330928ull, "ae6bcaefd4798536c58c75790901a4538975532161a72996b51f50733b0ac6af"},
    {"video/battledrill_10.bik", 10852936ull, "ef4d0a16c00099da645baee3d4a9e9e573c8804ba1a883018f707216a31e8bcf"},
    {"video/battledrill_11.bik", 10079488ull, "e91c237b00dc3f0ba4e1f00acd228800fc49b9596a79219d25e6798c5b202ca1"},
    {"video/battledrill_12.bik", 15219440ull, "1ca71ff9b1998d59d9ea04b8a596788a9ce2d766e9418fdca1fa8b2ecda3c9bf"},
    {"video/battledrill_13.bik", 46385336ull, "7ceaae6b44225f3270e33e22215be8e580c6223c55b3f90b4c0b192fe701258d"},
    {"video/battledrill_14.bik", 25173676ull, "5b1d1642d515300bb86a3f6acb30b7db219b8cc3b41730ee0fc66a4c90b5fac9"},
    {"video/battledrill_15.bik", 28998176ull, "8404f0ce650083dcb5fdd043372dbd53262df9e2f9bd86e3a7782cd1f9a884da"},
    {"video/battledrill_16.bik", 14909828ull, "d345811376e053ddf36b34b2a247f18e4ef0e36c622829947cd0848002aac85b"},
    {"video/battledrill_17.bik", 14467316ull, "20b7ab23717bd79fd0b606c37b36d32b88da9654d9ff66d93c2afba80ab91fa8"},
    {"video/battledrill_18.bik", 24036176ull, "9b33e0e0aa587c293754701e597bcf79e297065060516f889d002ca6618b82c1"},
    {"video/battledrill_19.bik", 29199264ull, "6f825bc6bbd957396033b16899dff4f22814107cc7099e4bceef5af7d643bf84"},
    {"video/bd_1.bik", 23516160ull, "e0bbea7d3b06ba381e24c1d28da61397bf578a2f174dd265c050c69d0e68f36f"},
    {"video/chapter1bio.bik", 13602144ull, "00ec834f065d24c3ea9af14f334d429691dc777b87450a32cb1a40a29d34fd8b"},
    {"video/chapter2bio.bik", 12100872ull, "941f57b747c60e639b30d84fd0ee84e0aeb38faa3cf64a57c6209c166202a72b"},
    {"video/chapter3bio.bik", 9087384ull, "56fd386665bd51725c19e5963a03afa50e4ef8115579bd782ac02f743b1c9c7f"},
    {"video/chapter4bio.bik", 10876928ull, "4cdfd1aff0153087c0203d97679ac2c0813d8940727620c36a1e8ce34506b5a8"},
    {"video/conceptArt.bik", 26712108ull, "765af2943a3f07ebbca7fd1fbe785488b3723f1f20ab411ad90d8ccd94fcc4a2"},
    {"video/hb_1.bik", 20853732ull, "397eee6302e36c17781d3089b2de226b68b87b77243b54bedd8dd97dc7fd85ee"},
    {"video/mo_2.bik", 26618640ull, "69b6e29d6d20efb7f0f6f31f6c7c33f521ad64b8e9cf20d8fbf9bd418cd84be4"},
    {"video/pr_1.bik", 43072032ull, "fc3b0ee7bda2c7bd58765220ec520fa4494a7e735f0430fc14ccee9ea4aa7822"},
    {"video/sr_1.bik", 36003116ull, "733b785579507f04f52946fa938f2852ffbaa2ed87ffe0da78c699a22b82bf1e"},
});

inline constexpr auto kThXboxUsa = std::to_array<ManifestFile>({
    {"chapters/AC_MPartscenter.pak", 12163072ull, "b65f2570637a7432c45f11dcd4b0b8048b8c95291460025aa4bb0dd35202d4de"},
    {"chapters/AC_artscenter.pak", 12052480ull, "caf23b6cdd4919f7dd6a30c13447933eebcbd2e27cc9663e51a923da60f7bb26"},
    {"chapters/BD_MPbusdepot.pak", 11857920ull, "aeeb15d6f4d739bd6db18731a95ab12987b459b879e039a05964dbbe4c94a6c0"},
    {"chapters/BD_MPendbusdepot.pak", 11067392ull, "1429822e288ddd7485533a8551c21e4afbffd3be9fd261038d5f95edb833409a"},
    {"chapters/BD_endbusdepot.pak", 11739136ull, "30fbc8b030c32bdc4beeddbd90548a13ef164f392d9dd1a2db39353191179734"},
    {"chapters/BD_startbusdepot.pak", 11825152ull, "fe8858ef1fd1d26a67116c4ed6b3dda885639b6a275d370df2c02370ed7346eb"},
    {"chapters/BH_MPOldtownbathhouse.pak", 11591680ull, "adf8acfa619b9d1df18e7767bdcdfc12bba9321f1039e4672e9d5155b428822e"},
    {"chapters/BH_oldtownbathhouse.pak", 11970560ull, "130178108178134326cabb7643817014ba3d5d8cf93a00321306bd775abab087"},
    {"chapters/BR_bridge.pak", 10926080ull, "1344cb8a5a16761a69c73ecb8667f956cf3761856362af360fcd9f4a87333806"},
    {"chapters/HB_houseboats.pak", 10360832ull, "b1c5bccde6d34db8131c23a664c2f6800e6d02d161f4e8bfdaa5bdddda6eb086"},
    {"chapters/MO_MPStartmonastery.pak", 9660416ull, "96a38a96a8504a7a6b133aea7e284a8aaafb42ca58298ee65d160606c14cb312"},
    {"chapters/MO_MPmonastery.pak", 9775104ull, "c644cfce34bd4abff798e67b4ee14ad9ca74981470f921718d60e7d85887e05e"},
    {"chapters/MO_endmonastery.pak", 11585536ull, "47dca378150642782b45b96739f430c0dbe25c364252aff419bc425cc659022c"},
    {"chapters/MO_startmonastery.pak", 10625024ull, "86131d0bca37de646cbabe212588039a6955a14813878ce43c30747f3c34d7e0"},
    {"chapters/OT_oldtownridealong.pak", 12191744ull, "3ff2e355f8fabc33ff5a49e7419ecb5ecdc058414967f40a79de2e36deca41c5"},
    {"chapters/PA_MPparliament.pak", 10291200ull, "f58c363e87a592252279f7da827095e4d11fc079078dcac4829905e7741ff23f"},
    {"chapters/PA_parliament.pak", 11171840ull, "1ac6fe82f174c1473c8f723595df04892841f62fc40e3e26e73d99f6bf6f5195"},
    {"chapters/PR_MPprojectsridealong.pak", 10639360ull, "73b41c97119bfec4a3dee4aef26af5266458774e0a7b1c14b566a154eb7f4611"},
    {"chapters/PR_projectsridealong.pak", 12146688ull, "67a2c8e109251f5e3fc20f196dfa5d94814ea1fa61fc0aa10a2ba938e50636ee"},
    {"chapters/SR_suburbanridealong.pak", 11718656ull, "0f4d6dace138c90475d2f0dbb84edaf290b9ab0ed0d83226b9705b336bbbbbbd"},
    {"chapters/shell.pak", 31700992ull, "1bd8db10f743ac38db58a4cf1235046be5469277e5c22330b46496b23fc3731a"},
    {"cinematics/BD_MPendbusdepot.cin", 3024896ull, "26d5e7a65383e9760868374979e1324561665fed7f70ca9e78526bac3d15fd54"},
    {"cinematics/MO_startmonastery.cin", 22228992ull, "5f85917a1f04f342408a3e7cc8a2e18d10d733d490a519d37870cd6d4c1237fd"},
    {"cinematics/PA_MPparliament.cin", 14942208ull, "44a0eeaab950b89c2432ed745e184c9319b180c13a90f7b8a7806ba4b187831a"},
    {"us.sku", 14ull, "41c32764b18c143f24a1154962a05ef8defb7e6ea75e6c81e6ecc902219ad179"},
});

// Europe and Germany: the levels and three scenes with French, Italian and German texts.
inline constexpr auto kThXboxEurope = std::to_array<ManifestFile>({
    {"chapters/AC_MPartscenter.pak", 12163072ull, "2f1d75d497a33350d5e93728a33afc3d1c07719cd28d113aecacd8e552cf5980"},
    {"chapters/AC_artscenter.pak", 12052480ull, "a1f9af2d324eca05a65ac4262a1f3f636a5640df1721ff37f4336fa734ee147a"},
    {"chapters/BD_MPbusdepot.pak", 11857920ull, "4b80de9557b5a43595e585b6bbd714ea48cab03a81de93a6030afab2ac10e623"},
    {"chapters/BD_MPendbusdepot.pak", 11067392ull, "8289d49c3033264797c06e6d9073022e17227bc8d871ddb5f728a75685ece210"},
    {"chapters/BD_endbusdepot.pak", 11739136ull, "348af416c892147d21bcb6e76f008986c50615d88c00468d5349d74903f44cd5"},
    {"chapters/BD_startbusdepot.pak", 11825152ull, "f9dc10179c30fd9c1cb7137c18e5e7a02ae3c36e9cd1912d2aad6b3e66235f63"},
    {"chapters/BH_MPOldtownbathhouse.pak", 11591680ull, "149cac6d4ff12e3325cfb0dda81ab76216903e8d3bb156003535213a23396e44"},
    {"chapters/BH_oldtownbathhouse.pak", 11970560ull, "955dba1d0a68582f449f1583d10bf87ba838ad4c97795dc8e0e625b6fc76f53c"},
    {"chapters/BR_bridge.pak", 10926080ull, "08a3d516ef7d0db3e11b4f3753b714978e860ae018ef617b92db1a8099a48660"},
    {"chapters/HB_houseboats.pak", 10360832ull, "e356a9a2a13555d453463b8ce7638f75f190d9481f9a16bf2015735ea8d73268"},
    {"chapters/MO_MPStartmonastery.pak", 9660416ull, "4d37acfaf965da5e4b5dbb097603f03d27b78d64538880a9d7776f713287a92d"},
    {"chapters/MO_MPmonastery.pak", 9775104ull, "2f1e8977a421e7ede59ca70c5ef8829b3e80cc0706debb61c0c5a5b5e57ef06c"},
    {"chapters/MO_endmonastery.pak", 11585536ull, "69cf4b9d7d2891335d9ae3a73e027445093aeac31cded4568f186d4988ceac5d"},
    {"chapters/MO_startmonastery.pak", 10625024ull, "2012608e622993a05c028fb6bca9e1152eb297700245c2cf2ca7300213fff17e"},
    {"chapters/OT_oldtownridealong.pak", 12191744ull, "0585b1b8ac708056961cc13ccb615a8df437fac3f57c0a2b8b5860038ae1ce3b"},
    {"chapters/PA_MPparliament.pak", 10291200ull, "4fa55fa70b4f302264f13959496090fd77561b1f7264426bfa345e101e130a18"},
    {"chapters/PA_parliament.pak", 11171840ull, "a8a8236e8819e210042e66a2837b88f3f7d7b85c329836e8b9d079c674cd6282"},
    {"chapters/PR_MPprojectsridealong.pak", 10641408ull, "7e00bdeff3a140bea4ec858278a81223b3b0f0841eb02f3de2a8eaece33e5347"},
    {"chapters/PR_projectsridealong.pak", 12146688ull, "c7cac1b4229cd2f64c535f05d8119003ebc192fb5904b4797c8243bba661b55c"},
    {"chapters/SR_suburbanridealong.pak", 11718656ull, "33cdf022e806020649adce2795f694ef1a1fc64129a7903bd3d685dd0b484214"},
    {"chapters/shell.pak", 31700992ull, "c9ad0b7aefe02c653a654f2b44bfbf2a14d15320856e8416961d323069fe799c"},
    {"cinematics/BD_MPendbusdepot.cin", 3024896ull, "6ad3476314e6ae96c7cda1225bca13439e43b51e3b87fdd4f55200eea6610a35"},
    {"cinematics/MO_startmonastery.cin", 22228992ull, "699f72fae15b12d50fb250f5942c55fd3ab23eb39c2ca3c33e2ae474575b5f2d"},
    {"cinematics/PA_MPparliament.cin", 14942208ull, "ac4f8669b3be62494556a83a530b9e974fc0aa92d5a9f4479a669deac08a9805"},
});

// Steam and GOG: the same files but one of the wave banks.
inline constexpr auto kThPc = std::to_array<ManifestFile>({
    {"campaigns/campaigns.ini", 144ull, "81aebd35bf7e39005f648430c2d07235da6d50d1887e5e6018831501e3bc75b2"},
    {"campaigns/FSW2_AC_MP.cam", 555008ull, "765b60887ce1e9a54b8b497b955f63297550640b83af65cc3d4c0bafa4e58744"},
    {"campaigns/FSW2_BD_MP.cam", 557056ull, "80863c1e816c4c25d52d9f26b9255d97e744f0730b32d5f35501a95f8b59ed9e"},
    {"campaigns/FSW2_BD_MPEnd.cam", 286720ull, "5f832738fed55277451d88cf19744a63149b950b9f4128f501899bd13a1fc40d"},
    {"campaigns/FSW2_BH_MP.cam", 550912ull, "cc46668fa511962ca5771b6a4ec5990b127ec5b64d15f7038b22ab63b504debe"},
    {"campaigns/FSW2.cam", 10979328ull, "76c4dcfcce0f0223aedc13e7fcf454ac8b75980dfa516d5fe4eb860fb7ee1d6e"},
    {"campaigns/FSW2_MO_MP.cam", 294912ull, "6e94fe57d49c8445a4e8238352f654b8dcad4ad988fe6079351ffdbd65051a0d"},
    {"campaigns/FSW2_MO_MPStart.cam", 559104ull, "cd3e58cce234030718b5e8430122c818c3b9097afe3cdd0b2d597dce56f0aca0"},
    {"campaigns/FSW2_PA_MP.cam", 303104ull, "d9a613f3381dc5f947c8c9e09bb068cebbb7e0e1d7d17e22c4bd88da53c298e7"},
    {"campaigns/FSW2_PR_MP.cam", 552960ull, "794a2d8844afe4bcef6f26632f55cbafb4ba5403df087c65e97ab4cbb3cf1bbc"},
    {"chapters/AC_artscenter.pak", 14827520ull, "b75f8235525f00533a608653d22dd4a76214a76431b34e36f2c6b60355995d35"},
    {"chapters/AC_MPartscenter.pak", 14905344ull, "5ea01a41d8852950ce4295060606db80840bc22d33c5831f873403e37849c99e"},
    {"chapters/BD_endbusdepot.pak", 14471168ull, "641299d38d7f5e1cb011ac78b1f3361c34642ac096c158011d4cafae3e85e7f3"},
    {"chapters/BD_MPbusdepot.pak", 14751744ull, "c9921685576b00502225a32c9f50f03be8db1e3a6500c35c96fcbdbbb997a6e7"},
    {"chapters/BD_MPendbusdepot.pak", 13320192ull, "e6b5292201c919ae72ed52d3a4ab884c9a1869e3006b8bc3ec155ff946967483"},
    {"chapters/BD_startbusdepot.pak", 14766080ull, "84fafcb407bc85867297bf0e8ef7b019c62178f32b46e3255db1e32afeb66003"},
    {"chapters/BH_MPOldtownbathhouse.pak", 14098432ull, "6750b02877758997cc5e8b21071f72d12cdd7b785bc876e5fa6981cd5e8ed83f"},
    {"chapters/BH_oldtownbathhouse.pak", 14565376ull, "7f4f697cf4404095568e6193bba141da7398e344318ab336f18b91f5b5cd2630"},
    {"chapters/BR_bridge.pak", 13680640ull, "a94d4beb6a90fa9e1e8a450680b2aa8abcd0506253f48f1aa5852e7a09b60e6c"},
    {"chapters/HB_houseboats.pak", 12089344ull, "7f255e052a2e4824f8ff7a440303c88242bbf695bf0d3f3d06d0450ca9c9c21e"},
    {"chapters/MO_endmonastery.pak", 13889536ull, "d09614b12e4bd744df8c0e18bea2bff9ffecfb444c36f34db0f3f415808e4a85"},
    {"chapters/MO_MPmonastery.pak", 10774528ull, "2ef978965db029ce5f79bd0c121b86ea86b205fa8d33da5cd460c8bba432dcd8"},
    {"chapters/MO_MPStartmonastery.pak", 11016192ull, "f18be49133beeecbb89cddd032563edb4eb49748c04b865b48570ea4d85c2aa6"},
    {"chapters/MO_startmonastery.pak", 12453888ull, "8d689ac65d4c1d2e09ecacdccafc5f5cca733868b892299d5ed48957c7a5b3c1"},
    {"chapters/OT_oldtownridealong.pak", 15319040ull, "b054218e5ff5de8940cbb0132962efdb9b0bd204cc95fcbc60fe3fc24952aa18"},
    {"chapters/PA_MPparliament.pak", 11988992ull, "9bdaa164d06ae5c5d09ddb982c2f14baf3cb473abce4ba7a8b5fec7c8b5105a0"},
    {"chapters/PA_parliament.pak", 13500416ull, "16165e6f5d040c1d6b20fea96c1f194c71671e3d18d00296e9db1d0738381f47"},
    {"chapters/PR_MPprojectsridealong.pak", 12660736ull, "e8268851ae95ff93d0463d480b70fd821487d9e9db60c90a3c72d95b064fbd8e"},
    {"chapters/PR_projectsridealong.pak", 15030272ull, "a0a7ab05ae5587c453ca6dc6e4307f259c9eb51e81afb7b3a660e91e1a4a2e74"},
    {"chapters/shell.pak", 31295488ull, "bb2f477df8913126224c546a6a9057d6c673e742a92d8f12f6d99e3425154bdd"},
    {"chapters/SR_suburbanridealong.pak", 14256128ull, "b6cc9913e3002be3253c0594ac7a4898665da6806c01d805ff95cac5a33ec77c"},
    {"cinematics/AC_artscenter.cin", 26191872ull, "3bc686d2c1be38289b8218dc669f744f36d100b8748c6e1bfbd4e4da7f1ad5c7"},
    {"cinematics/AC_MPartscenter.cin", 3768320ull, "a719da38fb82fd678d72f7f3b4000781dcefdf8ea05d43cf7071f5890ef53938"},
    {"cinematics/BD_endbusdepot.cin", 12554240ull, "039d61c962e68cda8197b54b756facd71fe0b7293e254ace26ceb4d93f6ece41"},
    {"cinematics/BD_MPbusdepot.cin", 8437760ull, "fec29d363c0bba9014dbfb6b3b3d935d1e100d5d91ab00132cf66f4b6faa90b2"},
    {"cinematics/BD_MPendbusdepot.cin", 3123200ull, "bdfe84e6ffc37f634b652d5a9ad156810705cc2ed122eef0f2b53375bfe20a0a"},
    {"cinematics/BD_startbusdepot.cin", 20377600ull, "9a6a00967f17ee3ef33f4ab32381515f6d83114368b5a4f1f2082eaf1ac9d89b"},
    {"cinematics/BH_MPoldtownbathhouse.cin", 1617920ull, "4a7fbf0fb476312c60c450b4b7358172863c27e7b9473f1ebd576e53517c2310"},
    {"cinematics/BH_oldtownbathhouse.cin", 19034112ull, "0ff11fdc0b93da1e10802962241a28115c9cf9ce4f5024f280a9bce8ca01eee8"},
    {"cinematics/BR_bridge.cin", 25767936ull, "1720928701261ea309659f1a482b1d50a97f62bfedd4cfcbaf9e3bb4dd765542"},
    {"cinematics/common.cin", 9009152ull, "ab76cb7d69fb0cd29eca870aabd94a02daa07347954ec432f1f0436c75d1019f"},
    {"cinematics/HB_houseboats.cin", 19841024ull, "1e35d4958c73b4237f27eb316f2de06aadb05ca01abd96ba371717f1551c35b9"},
    {"cinematics/MO_endmonastery.cin", 18720768ull, "a02821df9a565ab040217385de4c767daa845e3c44c4e6e564a432538bd1d13f"},
    {"cinematics/MO_MPmonastery.cin", 6109184ull, "2fca64971d4c5cb6b19ad6287a35e4d33ec3130f3a2222af4430bba20bfabea4"},
    {"cinematics/MO_MPstartmonastery.cin", 2080768ull, "a5e2cf359acdc773fb54e66289038dadda6e1b779b56215afb94b37a5392b3df"},
    {"cinematics/MO_startmonastery.cin", 23259136ull, "0c8620529b2803fbdc5459d5d34dbc203e45ac0c1008e6aa52c35385c67fc15f"},
    {"cinematics/OT_oldtownridealong.cin", 29384704ull, "5ca45bf346ec1a478b77e05e91e105b912bfa5a876bcfba444b3fa5b8055349e"},
    {"cinematics/PA_MPparliament.cin", 15585280ull, "7c96c5a741402e9eb37a759bf5574f1c3fa7b18f356e82a828d81c1b98235f49"},
    {"cinematics/PA_parliament.cin", 17852416ull, "e2039573d995affe99086899b924b8818ae95f2145c92d59f2814b128ea6ab3f"},
    {"cinematics/PR_MPprojectsridealong.cin", 3909632ull, "21aba97705b404a6d6acadb14553fe095b91898072c3bf08c56cb0a6aaa2b239"},
    {"cinematics/PR_projectsridealong.cin", 24887296ull, "b14b6277f176e1a0600072231254c4823d455430cde5e3d9fd58ab1165753591"},
    {"cinematics/SR_suburbanridealong.cin", 25571328ull, "6aec91eccaf024651a5ca937dd3a2a2cb4a0ceffc5b3cd65a8fb2ba85e882af0"},
    {"main.tex", 136413184ull, "984340baca3194a3aa4578615e70ce5f05794986fdcad9229476917308d3dd92"},
    {"video/battledrill_01.bik", 12369108ull, "8a535702020cd29db64c9b3dca0b8424b06de1f21eedbe2a77831ae6e81f30b4"},
    {"video/battledrill_02.bik", 12901216ull, "64b62aebae5fc43ea877cc89ef2a06b1a63ea2dbcc849b6f7f1c78714b5a76b5"},
    {"video/battledrill_03.bik", 14714116ull, "afdc3fa49a99f783d86a1bd4d03218d6f97f7b812941c1ce09fa6f9880a208ab"},
    {"video/battledrill_04.bik", 13405220ull, "a0e9a6475b233833e61f561ee636a2fd41bfd6916233da337bea17c09be7ae89"},
    {"video/battledrill_05.bik", 10676220ull, "102221cae2d58163a0a017f92cafd69cd6ae97735476b0366017cbb915ea66d2"},
    {"video/battledrill_06.bik", 8550056ull, "ce4db380b0072bf14c9013b4200bc7bbde518c01209840e94c4a4d151900253c"},
    {"video/battledrill_07.bik", 14361652ull, "c2d28b1a35e0cecc2e40cf7480ddc7c8d74cf9858e7d525cb53cc7ab08a2eb56"},
    {"video/battledrill_08.bik", 5658256ull, "211557cd5a4ea820bef7332c6d41df12fd97cb7996a57ef9d6a8139cfab23d13"},
    {"video/battledrill_09.bik", 9146384ull, "63ab2f83731dc6e0766b6517a0f2e26ebb9696423c856413971cd2308b1a51bb"},
    {"video/battledrill_10.bik", 6934972ull, "c9b7c94a07759e36869eb6827c53e44dfee48c0a930a5381ae793d52e6ec06a8"},
    {"video/battledrill_11.bik", 6426236ull, "89127bf347a348e7674650890f62fd124762cd9faefcfd1641d618a630e23911"},
    {"video/battledrill_12.bik", 9739884ull, "0700af6fa60165a52e1ac974f13ac0dd67c286a7d82fe55e651b656321f291e7"},
    {"video/battledrill_13.bik", 29536668ull, "18d2b6b02b4463771cfc67812493ff8ad29b21ecf434bca33c8c4378784c4d4e"},
    {"video/battledrill_14.bik", 16069780ull, "8e0e637acb22d0cd6dfb6e25c85377eecff412edfc73db86471bcb7f9f19129c"},
    {"video/battledrill_15.bik", 18498928ull, "d22bc0ffe6abf83e52a7e603eb7d8b59f537eee593e20f2cf88bf48817b3155c"},
    {"video/battledrill_16.bik", 9509048ull, "b70484a9374bcb42e0f93d0728b6f7c7328180c18547c849351b1b0d1ad2a04e"},
    {"video/battledrill_17.bik", 9238448ull, "0c502b311c5fb40bbf6a926723e5e5567e021a08487d255e7929dbf2f572cbd4"},
    {"video/battledrill_18.bik", 15330288ull, "9095261bb55a5c28a70545363d1c8b597eadc609689da69325bc63f66ba4a676"},
    {"video/battledrill_19.bik", 18755792ull, "4699de725baf289089754abc46b39c348d076cecad60f53c7517211ff2462eec"},
    {"video/bd_1.bik", 34793744ull, "41f8fb290cf202944b9b3b950a820af1f2da8c4dec5ef2ae92d4395e53455043"},
    {"video/chapter1bio.bik", 8716944ull, "90d4a4a6e37db37b920c8e6c8e3db5d399ec3dc4b380bc1d371dd2e2fd2aec97"},
    {"video/chapter2bio.bik", 7745516ull, "1522236e5b8e4a4673abc86fee35c617737f11167f3edb6e325f74a489a66c77"},
    {"video/chapter3bio.bik", 5837660ull, "07cec790769afbd9875f8fff7993b43985bfb0d81111d5ed66de3896b5e29020"},
    {"video/chapter4bio.bik", 6975108ull, "28a9960f22463f1fdd1b4bebb99b7e0208572e6159d5c57cade9ca91fb564e5b"},
    {"video/conceptArt.bik", 21795172ull, "2fc8856de60d2b26e4b3beda01a63b5ca8ddfa8d17e9a6f80e323ecbd888ebe3"},
    {"video/creative.bik", 3564068ull, "70e3e375ec383e996b08430f1d247b27bde4928e2b1f18cb8813086099778b93"},
    {"video/hb_1.bik", 30993424ull, "2a716a57fa7d1faf1d47975ce7354a7a7c9a167b09fa37ab274c38b070779362"},
    {"video/mo_2.bik", 40317440ull, "0cb25853d0091ea89a8c4527920267ec7ac19674a773fedb10d10cbd42dc363c"},
    {"video/nvidia.bik", 2192700ull, "c58dfeb6be6e060c154a209d052a5fe952c0133e6029b2c012ee800882055044"},
    {"video/pandemic.bik", 6151968ull, "2d6fcc7cfb33e051ba086f42d1607d4dd98a12d0f32d165460f273d9d4e36ba6"},
    {"video/pr_1.bik", 64913284ull, "88410965849c4d6666d7f538d6a47cdfd1aaa803ae12ae717313e9674d74acc7"},
    {"video/sr_1.bik", 54617512ull, "c30ae79ec92a60ee1a24ca7c6f6919e8d306174713069d28165d880ea4a38252"},
    {"video/thq.bik", 2405892ull, "534cde9e53357ff3c8d74c977f774386f067814861263773299603d7ab371752"},
});

// The same bytes on the five PS2 releases.
inline constexpr auto kThPs2Common = std::to_array<ManifestFile>({
    {"BOLT/FSW2ACH1.BLT", 367036416ull, "d44e03a5805f438b31d473564bf440c635178762d8f05118fae45045bc2ccbaf"},
    {"BOLT/FSW2ACH2.BLT", 380143616ull, "167ee98a5902c2fd2413ff5ac2bbd046c536685d985e59c5df4805bdef4f4630"},
    {"BOLT/FSW2ACH3.BLT", 308480000ull, "ff86e3e67f971a4774861f38bae64706140cd314988bd9823e99da7fd61ef253"},
    {"BOLT/FSW2ACH4.BLT", 328239104ull, "5ceb02985f516952da782a41739da76ae5cd3e7596d1ba697e568b21704342dd"},
    {"BOLT/FSW2ASHL.BLT", 9635840ull, "e7cb02c8574ec74edc5761cd7b3d87bd7b1c01f7da2af397b8b84fbbbe1c7441"},
    {"CAMPAIGN/CAMPAIGN.INI", 104ull, "b7317fb6c4e927b6cbe2b58489d3f2cb09fc243667046b6c470c6b378146456e"},
    {"VIDEO/THQ.PSS", 5570564ull, "ae9a05238cc5573396c478bc323e39bf612f0f70591f71b592b293d5873b581e"},
    {"VIDEO/PANDEMIC.PSS", 10780676ull, "278fef609ce51a45f52ba68ad02df3234e5e05be3a81ca875c2b2abe7e6d5003"},
    {"VIDEO/MMI_N.PSS", 8192004ull, "764d6b7e46000f1098104261d8a4187137fe5a2aaeb2a02f7c8f68011344b059"},
});

// USA and Korea.
inline constexpr auto kThPs2English = std::to_array<ManifestFile>({
    {"CINEMATI/AC_ARTSC.CIN", 815104ull, "26c3b1b11a5e05f4ccaff367d396b6c6a213d7c6041101809932315c98326300"},
    {"CINEMATI/BH_OLDTO.CIN", 614400ull, "1bd458bb0823148cc213a39fb1447c422fdd959b8d6498f1b75220e11743c3b2"},
    {"CINEMATI/BR_BRIDG.CIN", 1007616ull, "70b45287086829f6003a37fb01878016e6237cac500fceb94ba8098a4ceceacf"},
    {"CINEMATI/COMMON.CIN", 1368064ull, "804cbb2a0cd0a778937005a2a6656029d01df6ee38b77c0cd513dae2d7db5cd9"},
    {"CINEMATI/HB_HOUSE.CIN", 921600ull, "5c8976f1c75595efdee4f881a062254a07c4898704f604a1d54ada197e234108"},
    {"CINEMATI/OT_OLDTO.CIN", 811008ull, "a0f9a4d815bbffbeb2d4e1da90b8b79cbaa30f174732b43eeea248db5531a439"},
    {"CINEMATI/SR_SUBUR.CIN", 962560ull, "d8781f9e75ad878794704698fb92c379f3bbf82e3dbd668eb73275199ca377f4"},
    {"CINEMATI/BD_ENDBU.CIN", 980992ull, "3a06c4b11da3ac294f14de519d16eec93d7b05168583e6d04aa2c2fc8eee502c"},
    {"CINEMATI/BD_MPBUS.CIN", 755712ull, "3060d95baae6b9a51f57b51fa1f991c3906cb16edd02d8cb903575b2400751a2"},
    {"CINEMATI/BD_START.CIN", 602112ull, "f51796b835181a81e76bd32e95fd222eb430e0f4fc5290c9ab970a1a8fc9b45f"},
    {"CINEMATI/MO_ENDMO.CIN", 1146880ull, "19534f963e0d2b7ad5e5c47022c11d5292767a00c7bc5a0c62de26477e173681"},
    {"CINEMATI/MO_START.CIN", 837632ull, "55539d763ad3725cadb1c4936954483a3149f9273ce45ce833bd74b62183c055"},
    {"CINEMATI/PA_PARLI.CIN", 999424ull, "a191f2a47264627320282dd30337f395588c1bd025b647150aba053d45766529"},
    {"CINEMATI/PR_PROJE.CIN", 1445888ull, "b2500799b18bae6d67ba865edd96f169ff1a297c89e24cfa8ab79ff11023119f"},
    {"CINEMATI/AC_MPART.CIN", 360448ull, "48194e2bcff86d5821a14f1ee733ab7688e77ed216969e2f4ede9a2d412fb785"},
    {"CINEMATI/BD_MPEND.CIN", 73728ull, "35bcee89b6fcacde48a78cece40db6a750ea9ea24d3501b4a205ea95f511d7df"},
    {"CINEMATI/BH_MPOLD.CIN", 331776ull, "8f76f388269a9b9541ffd68afd1ff2b7f7581cd75ec1cc679bfa1edf10ea7b17"},
    {"CINEMATI/MO_MPMON.CIN", 315392ull, "b498960091cbc10efdc37d72aaa3d665dc595ad185cea54a992f6bfc28621500"},
    {"CINEMATI/MO_MPSTA.CIN", 139264ull, "2c6601fb254223c8a4eee392d9476975933b742590ea8405cc6433b3fe411156"},
    {"CINEMATI/PA_MPPAR.CIN", 796672ull, "bb89cb63e1d9c12764cab4b5a8473775b365c94e6c6648bd68d53e263f7133f0"},
    {"CINEMATI/PR_MPPRO.CIN", 94208ull, "58e1d19648285f2e556b6e6bc98bc87d95c8d244b95269e8c6b2db287bead901"},
    {"VIDEO/ATTRACT1.PSS", 29163524ull, "5cdf8e0e7727cce4824752de5e3bb7076cb0135bc07083b42a4647e4489f6b61"},
});

// Europe and Germany.
inline constexpr auto kThPs2European = std::to_array<ManifestFile>({
    {"FSW.BLT", 186093568ull, "8feb10ca6a922f076cf6f182360864c80acd00b4293987f5f00015d2d7c087ed"},
    {"CINEMATI/COMMON.CIN", 1470464ull, "e6a5ec28a4547b9a0070d3fa6f4c8d390a45ad421acddecfd73fbd2263a165b0"},
    {"CINEMATI/PR_PROJE.CIN", 2342912ull, "abd3247827b2124dc28c542e6401bff02d031fc8d10580e04a401f46fa81f30e"},
    {"CINEMATI/AC_ARTSC.CIN", 1515520ull, "cf8dfda91953895657843a2612490c4114124220d78b7743e0f47d50ca7ff3c9"},
    {"CINEMATI/AC_MPART.CIN", 501760ull, "697d91bc7c7b1a3d8653a738569868bd718e91d8e4424ca07e9d8e8628cc97e2"},
    {"CINEMATI/BD_ENDBU.CIN", 1466368ull, "08c82202387eb6792a2b7f38ec9833d22fb8700339c962300796f55ccf4001d3"},
    {"CINEMATI/BD_MPBUS.CIN", 884736ull, "e66829e2e59c97ca63c611c852af8e38433723b9d5f79bb0f024619de181c491"},
    {"CINEMATI/BD_MPEND.CIN", 147456ull, "e2f023d084592001baaeb7d066233819795aab96ea84d2d3ddfb0d2f740a3bac"},
    {"CINEMATI/BD_START.CIN", 1245184ull, "3e7071a45ebb39a9faa4d7525d3704c81ace9994f423d00b40d1ae8d7a16a77b"},
    {"CINEMATI/BH_MPOLD.CIN", 362496ull, "3185a1e1f138c9f1209cc70313fdb6c40306d335713b5d55e9a80666091b7f07"},
    {"CINEMATI/BH_OLDTO.CIN", 1218560ull, "e2c98a63091f9420e3bcef228852201d99fd06ce6fa3ad1cd16a6163c54532fd"},
    {"CINEMATI/BR_BRIDG.CIN", 1773568ull, "bf61003b3150a3860e58340615a970d3f2f5bbba9443686cea1a316fff8a1e6a"},
    {"CINEMATI/HB_HOUSE.CIN", 1777664ull, "677910d4d5d26beb883d84938e3a3d43ec6eac8bc197480f202604bb4e8448fb"},
    {"CINEMATI/MO_ENDMO.CIN", 1822720ull, "8a599067fd10ddc814d4b6d2a593ea46a4345714e8c2258c1cc7efe0b21b0387"},
    {"CINEMATI/MO_MPMON.CIN", 409600ull, "cc7bc5b1b974427c7fe6163d861234c77f7879f93fc13a47ecb8f9386063ffe2"},
    {"CINEMATI/MO_MPSTA.CIN", 194560ull, "96134e6a54b78e819b1040351de5ad85acb1a03c332edda94708aecbf6e15c2a"},
    {"CINEMATI/MO_START.CIN", 1517568ull, "8406aacc3c7f4da21aeecd069092d33cc9cb8b102ec56f7529f0309b171f35c9"},
    {"CINEMATI/OT_OLDTO.CIN", 1703936ull, "08098007893b483b7d1c88a87c4be5fc9775ddad7a1ee7751e3d20c0b1151bb4"},
    {"CINEMATI/PA_MPPAR.CIN", 1079296ull, "f918e651cc703240cd4890b3c055ace72a07b108e8cc31fd50c040fed6f54d99"},
    {"CINEMATI/PA_PARLI.CIN", 1515520ull, "754acc51ac0d24be44f9392169fbcc028aacce8d0767c61cffe2126c9c5ca0ff"},
    {"CINEMATI/PR_MPPRO.CIN", 151552ull, "7b83becb3eefade17ec5ec49ae8c22545d0a4239cddc6cb1b9247c519b9fb2fb"},
    {"CINEMATI/SR_SUBUR.CIN", 1837056ull, "9d8513674218538050f6fece443049cb76bd66e60838424c87278f7557396185"},
});

inline constexpr auto kThPs2Usa = std::to_array<ManifestFile>({
    {"SYSTEM.CNF", 77ull, "0ad4b8b5c0fd7239eab0716e70ca289b0cf8e1db5d2974f304c2dbd22b65ec18"},
    {"FSW.BLT", 181725184ull, "b011750e7d8bd484fbd6098f40a573f4e79866c1b41226abd4cea3f208832ac3"},
    {"BOLT/MMIVIDUS.BLT", 1471457280ull, "d0be82bf32007c1e63fcd8ba74d39e7be31479dbbc78a39baf9ee8b8683ddbdd"},
});

inline constexpr auto kThPs2Korea = std::to_array<ManifestFile>({
    {"SYSTEM.CNF", 77ull, "dce45c3134d35b17ec5d0d2b667700b4663053f61a5450e41ac0875747fbd73e"},
    {"FSW.BLT", 181688320ull, "d342a93d6cb1a8e8e0b24c87672c4fd23078bcc26398cd2fff885e53f2cc6085"},
    {"BOLT/MMIVIDKR.BLT", 1472604160ull, "e3b6510fdf84caaecb85c18cd8328a73626a773fa3d23751242e787eabaa7423"},
});

inline constexpr auto kThPs2Europe = std::to_array<ManifestFile>({
    {"SYSTEM.CNF", 76ull, "2d8e77aea6168ebef8e9d1f095b7bb8421a924453f4af69279dff6abdcaca101"},
    {"BOLT/MMIVIDEF.BLT", 1472604160ull, "9e455475306380954e9e2f8237e6f19251751e906d2995365759e5e7e9c8c956"},
    {"VIDEO/ATTRACT1.PSS", 29360132ull, "be411450c20f10515684cb07d8ebe7788e492762ec5889c091ea484df8039b04"},
    {"VIDEO/ATTRACTF.PSS", 29360132ull, "42154843ea0e4165ca872428deb78f0e4e139d23239e095b42169fb14c7b9d38"},
    {"VIDEO/ATTRACTG.PSS", 29360132ull, "1702d226d8209a8312a326a28f49cd31602eeaef83819a74290a7c63991c7bdf"},
    {"VIDEO/ATTRACTI.PSS", 29360132ull, "1de2d0c3b5b9c8dc702ed3573c799f1d5d3867bef0e8e0ede027309a33acb062"},
});

inline constexpr auto kThPs2Germany = std::to_array<ManifestFile>({
    {"SYSTEM.CNF", 76ull, "0f8078398079dc7f099142128d0c4f84d1be340b2fd4d0fd68a08866f9d242e7"},
    {"BOLT/MMIVIDDE.BLT", 1472604160ull, "d1d7f740a88d665e88372be137b2dd1507892baf52d686f4527cf1c1fac324aa"},
    {"VIDEO/ATTRACTG.PSS", 29327364ull, "24f0e34f2cdaebbdcb4404c91c57aa273b20e8541978aae4159d042a5dafccc4"},
});

inline constexpr auto kThPs2Japan = std::to_array<ManifestFile>({
    {"SYSTEM.CNF", 57ull, "70738223b673c515ef7871b49349c52051753c340766c268f5b892b994a9cfee"},
    {"FSW.BLT", 187752448ull, "b9acf412504cd1ca128bb2f3ab622aa252ef1da23da124c2e34f0e32aac39262"},
    {"BOLT/MMIVIDJP.BLT", 1472827392ull, "46f9e724162ae62aa353af3f760d504fbb80c7c0f6c49b647fa2fb85933aab74"},
    {"CINEMATI/COMMON.CIN", 1390592ull, "e592730b2b36533f242023407365478b2e45020b230dc58a9db7efcdf0d08dc8"},
    {"CINEMATI/PR_PROJE.CIN", 1734656ull, "03154df1685fa764d9f3a929dff9b1fa63596d4975cd59bcb0b863a0793199e4"},
    {"CINEMATI/BD_START.CIN", 804864ull, "d1dbc77bbbec373fec46c9b6bdcf4b4aa9e5f993765f00b7c0e0b75861463a89"},
    {"CINEMATI/AC_ARTSC.CIN", 1028096ull, "b0a8bbc364a84650303332e8a56a661e81816632a25d5a93bd7ac2d03ab0b92c"},
    {"CINEMATI/BD_ENDBU.CIN", 1136640ull, "d17fde07066f594d9c79be1a83154db0c504e08b46ba9dddbfed6988ee008973"},
    {"CINEMATI/BH_OLDTO.CIN", 802816ull, "6209f9516689778202e8148f28ad9fcf8bfc55d2a5f42911e4759f2152cc96b3"},
    {"CINEMATI/BR_BRIDG.CIN", 1247232ull, "74742d710b3e854a6383c40294037807691f300adc389672c510ce729e85284c"},
    {"CINEMATI/HB_HOUSE.CIN", 1204224ull, "f1d5c141ff5077ac7195b627dc97d09550b364f9271e95779941f9836da3a947"},
    {"CINEMATI/MO_ENDMO.CIN", 1368064ull, "cbb6af98df8d0c1bb24c1c1bee4ae4937b5bf546e0281d872b9c5dd0e61f8cfc"},
    {"CINEMATI/MO_START.CIN", 1052672ull, "61f35a869d120a68e8b1c9bcb40e54ae703fb9175ac03d3766e1751cdccb5d8d"},
    {"CINEMATI/OT_OLDTO.CIN", 1091584ull, "fd38d014f462498e6860c3f2017dd8fefd383bee9bea372bf8dcdd5e7fb8d6ca"},
    {"CINEMATI/PA_PARLI.CIN", 1171456ull, "ba403d3873aa36e557b61dd6766f1273a58853273907bfb6590990a0a446fdff"},
    {"CINEMATI/SR_SUBUR.CIN", 1247232ull, "f9e96fa7b93cfad230dc8a481896ddf8d23e08e96f19f20e958c16a46ce9a35e"},
    {"CINEMATI/AC_MPART.CIN", 407552ull, "929713775a4a08c4f20b503877edc1abbcb6736f61a74958f6277202cfa700a5"},
    {"CINEMATI/BD_MPBUS.CIN", 786432ull, "cc0689425fd8e6dc6b9f2e84e23722155cbcc3a7659cc37d237cdda9f39d93d7"},
    {"CINEMATI/BD_MPEND.CIN", 98304ull, "c6f7c8496f92185f768d34b672ac723a1262b8c6605a99c7e31d73d907ee16fa"},
    {"CINEMATI/BH_MPOLD.CIN", 342016ull, "96badb5fd1006f55dbfc25a2462614fddf14389d55fd815831990f332651a2eb"},
    {"CINEMATI/MO_MPMON.CIN", 344064ull, "38fbb60bfc0ff5251d8c36754c94f466f6b6da8fdfdc29657719e3017c256b7c"},
    {"CINEMATI/MO_MPSTA.CIN", 157696ull, "66ac92cc95b1ee379f963a8bc1050691f634d2bbefbe87e9ecae330a34230501"},
    {"CINEMATI/PA_MPPAR.CIN", 890880ull, "96843d4a1366dff7a9bffb7d23a78ca63511ecf7856e930f7b6b629643f2e29e"},
    {"CINEMATI/PR_MPPRO.CIN", 106496ull, "a0b29a18dac447d10d6d5b2577984419e6685663b34a26dd40f2648285928324"},
    {"VIDEO/ATTRACTJ.PSS", 24313860ull, "b6314059d5ed4c0fcfd6e7d3f22b2d553993f316fa8ac01096ef6d6c9c4db7e8"},
});

template <size_t... N>
constexpr auto thJoin(const std::array<ManifestFile, N>&... parts) {
    std::array<ManifestFile, (N + ...)> all{};
    size_t at = 0;
    (([&] { for (const auto& f : parts) all[at++] = f; }()), ...);
    return all;
}
inline constexpr auto kThEuropeSku = std::to_array<ManifestFile>({
    {"europe.sku", 14ull, "643bdca1706e1db2f01e4b45dd32bc48d103c7c544b2698ca4af17fe5a48d531"},
});
inline constexpr auto kThGermanSku = std::to_array<ManifestFile>({
    {"german.sku", 14ull, "d1a73cb39fcb8c00714ee164d52fa2514156f20ff05a5cdf92395457cfc3918c"},
});
inline constexpr auto kThXboxUsaFiles = thJoin(kThAudio, kThXboxCommon, kThXboxUsa);
inline constexpr auto kThXboxEuropeFiles = thJoin(kThAudio, kThXboxCommon, kThXboxEurope, kThEuropeSku);
inline constexpr auto kThXboxGermanyFiles = thJoin(kThAudio, kThXboxCommon, kThXboxEurope, kThGermanSku);
inline constexpr auto kThSteamFiles = thJoin(kThAudio, kThPc);
// GOG ships one bank with 54 damaged waves (notes/th/COPIES.md): its own checksum.
inline constexpr const char* kThGogSpeech = "42e351dafac16b622ecd9ce67708feac2b2e9c5d61160ebfb646ff3b049d833d";
inline constexpr std::string_view kThSpeechCommon = "audio/speechCommon-hd.xwb";
inline constexpr auto kThGogFiles = [] {
    auto files = kThSteamFiles;
    for (auto& f : files)
        if (std::string_view(f.path) == kThSpeechCommon) f.sha256 = kThGogSpeech;
    return files;
}();
inline constexpr auto kThPs2UsaFiles = thJoin(kThPs2Common, kThPs2English, kThPs2Usa);
inline constexpr auto kThPs2KoreaFiles = thJoin(kThPs2Common, kThPs2English, kThPs2Korea);
inline constexpr auto kThPs2EuropeFiles = thJoin(kThPs2Common, kThPs2European, kThPs2Europe);
inline constexpr auto kThPs2GermanyFiles = thJoin(kThPs2Common, kThPs2European, kThPs2Germany);
inline constexpr auto kThPs2JapanFiles = thJoin(kThPs2Common, kThPs2Japan);

// What the first installs of the Xbox build held besides (their file list's id is still a good install's).
inline constexpr const char* kThXboxFormer[] = {
    "video/battledrill_20.bik", "video/battledrill_21.bik", "video/battledrill_22.bik",
    "video/battledrill_23.bik", "video/battledrill_24.bik", "video/battledrill_25.bik",
};
inline constexpr const char* kThXboxFormerId = "97b8f9d928c89442";
}  // namespace fsw::install
