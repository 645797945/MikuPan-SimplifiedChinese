#include "mikupan_xbox_character_scene_source.h"

#include "mikupan/rendering/mikupan_font_identity.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace MikuPan::Xbox
{
namespace
{
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t JapaneseXboxExecutableSize = 1851392;
constexpr std::string_view JapaneseXboxExecutableSha256 =
    "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def";

constexpr std::size_t SceneSectionCount = 9;
constexpr std::size_t ActorMotionSectionIndex = 4;
constexpr std::size_t ActorMimeSectionIndex = 5;
constexpr std::size_t MaximumActorCount = 4;
constexpr std::size_t MaximumMimeRecordCount = 20;
constexpr std::uint32_t MimeMagic = 0x454d494d;

// Source of scene, hash, resource and group fields:
// local-xbox/verification/miku-all-scene-contracts.json.
// Source of xbox_scene_bytes:
// local-xbox/prepared/resource-map.json actual_size, rechecked against the
// physical Japanese XISO. Fifty entries also equal the contract's
// rebuilt_scene_bytes. Scenes 1320 (306272) and 2100 (309248) are shorter than
// the PS2-reconstructed containers, so their actual XDVDFS lengths are used.
constexpr std::array<MikuSceneMimeSource, MikuSceneMimeSourceCount> Sources{{
    {1010u, 988u, 556u, 509u, 684736u, 0u, 7u, 95328u,
     "Media/scene/chapter1/scene1010.scn",
     "cf428ff143b6453c4c6c665a07cb991ec7d62e4206bf3c7d686f5fd45c66bf14", "e586bc630647f4a90c7e6ef7d9565b6e8ddaf4ba7eae91b6b0a17cb19abafa59",
     "871bdf6b92106be619b9596e15f9519ed8e528d17176edbfb738251b3e481f64", "401632929db6df665eeaf9fc016c95f91eae6b7eec830c7b3e293a5c7e3f232f"},
    {1030u, 990u, 558u, 511u, 440384u, 0u, 8u, 114080u,
     "Media/scene/chapter1/scene1030.scn",
     "ef22c70cd2cdf1f808de52fdcf38eaa46957f6aea55a63a1f615393058dc542b", "7893cdc57e20457b84ec68fe44ab86cce41916915db7e5e5b4a6bc2debe46e8c",
     "04009f7ea4f70f4ea92c8d322132ae0136bcc01c689e6c6f9fd3deda1e860b44", "8f1fb41608ebbdd2e2e514cb336df87801da1e10e3785768d314b0cbbb2130f8"},
    {1034u, 994u, 562u, 515u, 344896u, 0u, 7u, 61728u,
     "Media/scene/chapter1/scene1034.scn",
     "609dd819f2fee28954f81ac9bac21957dfaf401cb822537967288752fceaf12e", "89306d91880d5f9b8c8f825f7754d76964a81b8c6338b161afbeb6cbe80851c2",
     "315689e056214ea82b2791ecd036dad684806a3991db5124faac863ba00813c1", "5de6ccfebed59011121c66332cdea037f2eeb9ae283587044dca7a8a14245bb7"},
    {1070u, 996u, 564u, 517u, 313728u, 0u, 7u, 84512u,
     "Media/scene/chapter1/scene1070.scn",
     "7159750cd1c05c69529521dcab3852cd224ac21c0eb352f54ae42fbef07a6c14", "eed6369e326511afaad4e6da88e327f1c296e4916cba237c2bd60f006c0cd31e",
     "bc3374a5b67faf8da17c82d8cc94a856ea086275c8de8323e494a4a0aad779b1", "05523744de34df2533d1f9992712e3bfe373f5fab34163fdd73eb309f3d983c4"},
    {1080u, 998u, 566u, 519u, 490080u, 0u, 7u, 48528u,
     "Media/scene/chapter1/scene1080.scn",
     "b78d66e84b394e2f98a54b173372e84431e0bf0c341a0c4dd3f8c8edfbd276d2", "9060b1426109461617dcf59e682aeed04bb05df20e421bcdae1a83aa2bc2cf86",
     "191d78609d8ff60f2175406e9f7701829e3fb44ccd3def4ff64ac2815000c0f8", "35d5c30ce1b3266c93a8446b5c3584a03daa7c2fe56e8bd618aa277bf5c150fe"},
    {1090u, 1000u, 568u, 521u, 392976u, 0u, 7u, 83712u,
     "Media/scene/chapter1/scene1090.scn",
     "1bca2197c930ee0be57454cd6346b534ddeafac38c26e5c3aa909b4c90cf8aff", "bc8c86d11b60f0df5fd6597a1c8581433dba48a947af32c2672dc72e57a2f716",
     "ba8cea1ef7101d87007ab6909b0457f81cc61c77e36416580b411832f2f16720", "dd7e7f607df4bfe4a24e07af39cfbcceb8f2ff7f4ee998bb60b388537f6db4e5"},
    {1100u, 1002u, 570u, 523u, 377104u, 0u, 8u, 88880u,
     "Media/scene/chapter1/scene1100.scn",
     "3405966377ab6f4b15446860b0c53d1d0abe8158633bcbf9174e4a65916366f0", "42326689d56afd319b3ae17903987c7378b6b10a8747d1587b3e928ed62f7eb8",
     "ecc33274b0ffe609768b5c79dfe7fc3eb00507fec131e92a2e2eb96c84661e47", "53ce9658b1bef6bcb267582f9d4b445c0a72819e709b6159e433968f9b823b1f"},
    {1102u, 1006u, 574u, 527u, 352464u, 0u, 7u, 69472u,
     "Media/scene/chapter1/scene1102.scn",
     "8fc0bade729456092fab447940fa5cd157325b47f83924ea0fb3dd2c4bd3d489", "b74909d16fa0dfaac856659528ab1be78428d22bcff3fc348a46182f909f3b46",
     "173de47fb7f7bbd6cc29dff44f85e114f1951fb2e97a02764d8822bc36168337", "6d6c02337fb54bae36529015deab5fff53101dd74acb8a96ae2cf4695689b354"},
    {1120u, 1008u, 576u, 529u, 1316112u, 0u, 6u, 118352u,
     "Media/scene/chapter1/scene1120.scn",
     "73a890031a4a09563547f8cdbb868cda47e9a3090b86b105bb71891bc554938f", "53a857a92d2a7471679c8b1b6ba796964ca53c8597c360be01db6984667b6d41",
     "78dc6c1c82da5ba438b8f48f2dc9d3a8c8ee8d368ef1a98511f5221e1b562b94", "c43d2175f4fcbd4d14ae302d59bf88086d6e49702abd0c30a8914d70ef95544b"},
    {1150u, 1010u, 578u, 531u, 252192u, 0u, 7u, 66624u,
     "Media/scene/chapter1/scene1150.scn",
     "f9642583c8c914cba4b7f639aac781b1852dc5aa66b8194e718414400e0ad529", "7ef948f7665f296eb77b7e813d5be189be9a2815c3fa19abb25bf28f90c34bff",
     "f212c98e1d87c2c16aab42e2601931409f5f60f3a19a3f131ec6537b4f6e572f", "0dbc8d8c37c6cb6597ed90c6aab7fa982becbc3ab98216f6cfd5163a91a1b609"},
    {1160u, 1012u, 580u, 533u, 1046672u, 0u, 6u, 83648u,
     "Media/scene/chapter1/scene1160.scn",
     "5f6f1bab75f16a40e89a2084383d22470a0ba75d1ffc3ed4a1b8e5552eb72e1e", "91a3aa935bc0a7d4e9dd0a24b7668ca58375b601628318f4034e279706c96d64",
     "61a7721f2b3939d58c564ab9f4c2c369ac77fc57efb61edaf20f10d3e03b332e", "e82180e74ffb724d0f82f345ed8a93d471ac16761ae05ae5e6bf33d3e09ac58b"},
    {1170u, 1014u, 582u, 535u, 375120u, 0u, 7u, 56944u,
     "Media/scene/chapter1/scene1170.scn",
     "c52303e3cdeebc961900cf4dd03420569f7302013ea26591a25566f2b0a1d340", "3213983b584afaaa525105fbf5a3559e0275319511f7de6625a6a7d8b9e7dd3c",
     "07395f28b0e1e6373381630fd9c805917e83b1792121f9e882b3c6ac822aaa5c", "99227c4b6969dd5e212486dcbdf537e5b5ef5c27161c67a9f4fae80fe30bc5ea"},
    {1180u, 1016u, 584u, 537u, 1552368u, 0u, 7u, 121728u,
     "Media/scene/chapter1/scene1180.scn",
     "2037bae2a17d0facb42ad0b869359949e3a3347f0a4e51572ceafd1d115fb0fb", "bb34ba27fc275a6ab42e7f5eae5315e97ffc414c82d0e4e001f3bdfd4e9df42a",
     "5f4da394cb1a0a08302758abafdd16b085881a917d6318cad9aa95bb1f544ad1", "3a018bffd05d09fb97f2fcd2012f7120e026ef4615e7d21ad79affe3b4dde51a"},
    {1220u, 1018u, 586u, 539u, 454224u, 0u, 7u, 72704u,
     "Media/scene/chapter1/scene1220.scn",
     "0b78dd768e29aaefa18a1203af77c03bdf5a6a640b8a707da4c6c549c58844c6", "49d5699de593971d4f7cb9b5fedaf83d611b331d4428e6b8ba9cebf88e99a8a3",
     "e2c29b6e868cb66dc7523b2c8d668d7920e681ff8853774477048be4276abf4a", "5596b466fccfa7122f8ce980c13114a3230cea7995500186f55e5192914a0b9f"},
    {1230u, 1020u, 588u, 541u, 943312u, 0u, 7u, 77600u,
     "Media/scene/chapter1/scene1230.scn",
     "cb6c66df6ca9daaada2a2f2c044e099996acea47d83ad83eabd1b3be868b7a0d", "d96dcb02c2a00a7371cc936f555f93cb64904c7aeabf25778b07c458c833eee0",
     "2ea0cdc7f720574032d5dfc41d20f6a61bcd4bf26e3db8d7c5d9d9fdbe5b1e49", "141e07b477fbd90394f05a5acdd213c4940e20cecca3406445628318a23ab8dc"},
    {1250u, 1024u, 592u, 545u, 605088u, 0u, 6u, 87632u,
     "Media/scene/chapter1/scene1250.scn",
     "992ccdf5f39aa6cfc145a4be5be592aaab4b7881a21eeae9a35f9b9a90574e99", "f5737ad561ec97ff63de17c9be031322605edb54ad4092628a63e79968a04ba4",
     "c01e4b9fc8b24393c5550c215108e77ad92619b8b9f7ed226f09abb3622c568a", "d680127c77e255f924bc579cd01fada8effcdc7561a035649e53a7fd24fb7978"},
    {1260u, 1026u, 594u, 547u, 1060576u, 0u, 7u, 97456u,
     "Media/scene/chapter1/scene1260.scn",
     "aa2169a78806189fb1ee25963dd4fcfb22d579aa9fd2f5c6512eaa8110c47141", "a90279bd193367f133ede5eff25577eef48527519dddcdd0917918e0bbdd995f",
     "840ddb5c4ec47dafd2adf63fa518cac5069aa69d7a85e2740b8efca857ea2a85", "471afd88b2a47c97d0a229f884693a8dcd8fdcac7cae72215832837318d28a16"},
    {1280u, 1028u, 596u, 549u, 499760u, 0u, 7u, 64272u,
     "Media/scene/chapter1/scene1280.scn",
     "183108653b7b7dd154d5839d8cd9d95184afb1868192ecb3cb8e87e0bbb4ecab", "d88969245869d64cece3ebca133b807955c1f0fdaa2ecde354bab45d43b49b95",
     "df9c0f472b3262fa604e9ecee613a8f270000ce2f42b0479516d8471db31651b", "c826daa39415ba83d1681a3084b76bfaca48c9b21ab5243f61d4c06efc79a942"},
    {1301u, 1032u, 600u, 553u, 1059472u, 0u, 7u, 113552u,
     "Media/scene/chapter1/scene1301.scn",
     "b29d6746bfbd40cbcf36d5258263cf31f8a8eacb2a87003b93a30a168b30e30f", "73b8d6fe1aa1751f1a2f1fa22651e450e5aa90c7b7904bdbe1c45cf247009640",
     "0ce46642ce8a470c9e9a8408d198fd6f4571f4e979bb640f6a550ffa5bbfdee6", "3bcb2ac50c34228b316394c02e01cc5b7a751df1b0a11ed667a58ac1a8cc49b1"},
    {1320u, 1034u, 602u, 555u, 306272u, 0u, 7u, 46816u,
     "Media/scene/chapter1/scene1320.scn",
     "40a2bca9a8bb134194ea661bc3ac375a8b01c56f0d6c314c3d1df9abc5a96bfe", "94b151e001c9c4da6f000cbcbfeebbde7012aea08bdfac26a3c5a5c1526a3335",
     "914b5f57c18557b1831b59a7fa241ef3c6eb5aaff18952e6457eea0d6b2ebd8b", "5b0d4856eaf1fc2a0b44bd5b4142a9688840e4864fed5cb12a658b4e51c4aef8"},
    {1330u, 1036u, 604u, 557u, 275040u, 0u, 7u, 46592u,
     "Media/scene/chapter1/scene1330.scn",
     "2e6fb7029b5d2fcb1a55dde015bc0c8b40f89869176baf52f0369928fcee5f9c", "e530977b29f58de8eec4823187ff7f01e82e4869f2a7465225396e3c9a72fcb1",
     "63c680e7f5113cc04175a86d49d33ffa4125174673cdf31a0f34a25e2716694e", "525fd7b99b76b70b720c92693ff533e62b4d51374a72f74434ac37efaf6e5d08"},
    {1410u, 1044u, 612u, 565u, 785264u, 0u, 6u, 88112u,
     "Media/scene/chapter1/scene1410.scn",
     "8eb666a0794dd6a2e49c461ca28e084b3cce4323ee2bf9ba8378513724405623", "52a51144c34b6bb68ddd37d5c2ac0549e161e51e0b42a680fb1642b92ed7b095",
     "80f64bb49a29fd4219e9f240253a7cd57a6199fc0e53ff7510332a8109ee6f09", "7063d0dd60e6b85d7ca1ceb05a621f389a4beb7aaf55847905987e5b489b739b"},
    {2013u, 1048u, 616u, 569u, 240912u, 0u, 5u, 35776u,
     "Media/scene/chapter2/scene2013.scn",
     "70b2c7401d7520881e354984b90dff04ab7974ff7c318ffa818bba7e06844b37", "08bbc8d10547c4030d4f7dbc9c5d2dd81311f992c5c45f9564a22da83223af23",
     "1ffb560ab841f4edff78e0085f5098dd46d281c5e3f2139498a4dea8563cba03", "9efdabbab1689c2e524faf23ba732742ba02503aa229c787b98fbecaa8ec6104"},
    {2030u, 1052u, 620u, 573u, 810384u, 0u, 6u, 60752u,
     "Media/scene/chapter2/scene2030.scn",
     "0a20154f7c43de586103fa340acce4513a4369db24ae1bcc7789f345f90da429", "fff4cfa19abb479b8e43d25aadb90bd4b57860622e8a2fa1c3d44ec7a687d0d8",
     "6a5b7f07f6a6e6acf9095fc2809c6d1442cf245819774e9c985f84e66ca94035", "251f90d5fea339f1829a635e8477a654d44e295d79f441739b7156b5d4b313bb"},
    {2040u, 1054u, 622u, 575u, 791456u, 0u, 7u, 50608u,
     "Media/scene/chapter2/scene2040.scn",
     "0081ca41159d230a292d45ba868e706355176c3214d17a7062b21b67cf6bcd7e", "0e9a83ecff9c2a5ae6ab805258524a295ca6d519224770413203cfe3557e039e",
     "9a58c49aa4937ca88b7b83b41761fe3849eaf19f1a078b1f5b285fbd168d9aee", "e833b0df543ef63d2edaf6d21f90e3ea606122d67381e75ec22a39716f6e887d"},
    {2060u, 1058u, 626u, 579u, 514432u, 0u, 6u, 72416u,
     "Media/scene/chapter2/scene2060.scn",
     "e9d45d965a42edd7312e72c49a7512e549b54e82e7a62a3d360942b64a30259c", "31be239ad6b0411ed2b80dcb55c301ac4b2f0f1f2ab3d9fee83b1ae4e129db44",
     "6a9687ffe3ad9ec40732ac637d5e738262dc2f06b8a243467a37b4fbe59b7769", "cab60ff3764719076f602052809d5aa3cb33a43c6c29e455b1c3861d20c41de3"},
    {2062u, 1062u, 630u, 583u, 63824u, 0u, 5u, 35776u,
     "Media/scene/chapter2/scene2062.scn",
     "31b71cc06ba89c3674dc1defcc6084b608ef5d1ae72a6c64350c03233fa9e1e5", "08bbc8d10547c4030d4f7dbc9c5d2dd81311f992c5c45f9564a22da83223af23",
     "f55e27f79904babc605d75f561fd4ec3fe47f2a1370d236652c27b59cef276ac", "9efdabbab1689c2e524faf23ba732742ba02503aa229c787b98fbecaa8ec6104"},
    {2070u, 1064u, 632u, 585u, 173008u, 0u, 6u, 54256u,
     "Media/scene/chapter2/scene2070.scn",
     "6f6e8fd6b931db70ed6b4785224afea1a13266b4a1f226d2e70cab6794ddfc07", "a45d3de6de6245d6a36e07f1e59308fc1a8814bed9849ec999b0f96986899b74",
     "6b414970e101a0fee1d9d513bb3e632b5d20fb690743adaf39f4e89e0ad1d65c", "75edbf4e58d5895b74d9e4fd39c8e6d8e647a9f5d76885647d6eb0c9c9e35642"},
    {2072u, 1068u, 636u, 589u, 347824u, 0u, 6u, 57136u,
     "Media/scene/chapter2/scene2072.scn",
     "7890f7dec6e262e05effff077a82b3c7eb3030a4546856a09c3d3cb5a5b7581e", "b75ecba8d69713e790441d1cddb1f1f63f477d670712c3e788d35b83f6db0d97",
     "15d003acdd23b737085ef6d2758a37ba21fdfa89d34b67fce0f67a5dd6ec5c83", "c81a8b3dbe0c4896dac49f42f4ea15662e32ee825640bb4396042065c08aa439"},
    {2090u, 1070u, 638u, 591u, 627472u, 0u, 8u, 100800u,
     "Media/scene/chapter2/scene2090.scn",
     "713fc9682b5f040fbf267fa22300260a4a6716ca166e857185624519b0d54232", "ac60a7f7e7cf47fb103d05c88ab1e741c7ea9313eedebc1153e1ffa28676e5c1",
     "39b02ad2389cdc5b5d5ed5aef71d55020500313ec2e598395be20bc883242390", "b97830a4d7d550a6bc259a10cd38ed6f036766970c93ed0bc7ec3db60f7506b7"},
    {2092u, 1074u, 642u, 595u, 485568u, 0u, 6u, 85936u,
     "Media/scene/chapter2/scene2092.scn",
     "fc384132103a3acc556bf18b13dd54bfc19f5dc27fb123beee6cbe49848a6d21", "8eabc6f577982d25370fc4288300f8632b0bf20b4e19941461b20f0e8ed70468",
     "c54a582c44296f86cd7095be716a79363dd52a2a2b1c6844d9ed4778383e83f4", "d3446bfe5db468de1d34cae7569cf8fbe172dbde8fcdd6a420aa86adf7c53c80"},
    {2100u, 1076u, 644u, 597u, 309248u, 0u, 6u, 68832u,
     "Media/scene/chapter2/scene2100.scn",
     "aa59117555cb67cfe9d6c3671fb971234b9a0c2b93cc5c3c4fd8337a98926d53", "a26643c584558d63416a29172486934a8168735af6367d4dd8548656b1b22315",
     "6ff98ae00f1bbb579eda03c260b1ddfbdf6595b88d96d6fc8f1523c582f53dbf", "3f634883ab868fb938876d18fda5ef7c6bcf3db685b88401d853acaf9fa5b56a"},
    {2130u, 1080u, 648u, 601u, 194176u, 0u, 8u, 66752u,
     "Media/scene/chapter2/scene2130.scn",
     "3324e3b144c600eaf85d23b4cb6de115a668485ef4e4c148b6333661fa97b7bc", "d2091ab350878ffa180f78038663d1b0b9a45f3455e8201c7aad9c8989d33305",
     "c91159560c0b21d2a15418c36daf4eebd5db776f5c1ecdd6b10b66b62f0d9df2", "0867351a45be1a23bef9201d95778f4d343f5fc10037434f46ded20b78cf552e"},
    {2132u, 1084u, 652u, 605u, 213216u, 0u, 6u, 56576u,
     "Media/scene/chapter2/scene2132.scn",
     "d1e78ea8b4fcf1d9735b175a5e56564a27ba68d61a219afa8c43af09f41b9da9", "54483ed120ca184c7997404628138612411cc3b098644fc7c4831cca843dfaec",
     "ef68a073b97f44fd4da92261608402da2b76998d861d1320b9043d401667c82f", "4b662a36b4027d6acf465c614443fba5d1d9b968621dba4d6e99c9cd7291d359"},
    {2140u, 1086u, 654u, 607u, 491328u, 0u, 7u, 67504u,
     "Media/scene/chapter2/scene2140.scn",
     "c6ff0c008de3f3b8013389da8ec8c198b9a93572f79c31d72fb4e263ad796f71", "f97a254495e707412436cf4d234e482f0d44b6ef20294ac1197d2126f922a110",
     "74ac2972f0c7ad1fca348e5931b955ad2f0668cb6ffb13c8f2a849dda1a54d09", "2fe04b595b6ea8cd3ba8de42187caa4f07c1a17c15dee2be567bee916dd1bac5"},
    {2141u, 1088u, 656u, 609u, 827920u, 0u, 6u, 96400u,
     "Media/scene/chapter2/scene2141.scn",
     "025a1a03d928fcda3e3a838fc14fc89d92db6a6b2ae5d926e040f243822cc644", "4531c479f16396800c22b8c3f2b9bb42ad627fdb64520bc8acf55af071203f8f",
     "2542c8a17b9b682470cf8fc12c5770f1a2e10484790afb6c2a43f353a151a2b6", "b1877f0c0142e1dc81a73c1fc9604daffce8eecc798d312f1419dac0873d7f61"},
    {2150u, 1094u, 662u, 615u, 788448u, 0u, 7u, 121840u,
     "Media/scene/chapter2/scene2150.scn",
     "e6e7852479c10ea787b2647e0720c040c6b21f7cc0381c3d092151d6d268d85c", "8fb0e002e46ed604427c193cf7ad707cb9fbe1a3045e17ade618d68e368f0009",
     "061e6fdb6a08a9813621ba9374599d92f410b833ac103ee0c9d4df28bc25656e", "ed7cde449950a64315418ee06d20d8796e49581fe26d11bfbbd83af4f753794f"},
    {2160u, 1096u, 664u, 617u, 314016u, 0u, 7u, 75440u,
     "Media/scene/chapter2/scene2160.scn",
     "1886b9f1714499710ae65d1d669ea92cf4a39af5ea6f4c188697edb5d3eab8e6", "b6b7d4d631e6900e0ecd9cce71f5af6303b07f5b9be3ef932d07b23afc7d6bc9",
     "57378fd2e4ed0d47dab243ff28f316993882615331ce1b8423c8ac536aea8a01", "c0d60b9a5c32c7607200ff9f1704ac5ed9a1b4e6005761a2715b01f1d6769cb6"},
    {2170u, 1098u, 666u, 619u, 133696u, 0u, 6u, 52240u,
     "Media/scene/chapter2/scene2170.scn",
     "f7cf0b2374e88a2b8bfff4d2d6092ba49ac97f2fe176487836207aebb2df36e2", "ef2e6ecc872aed9c8a5598dd2c0c0a529ea329788f83e56286a5f00c1db51bcd",
     "67bf997be0d79f18c963bea5ca41adaf8776c9152c5922d5b67daaead4e020aa", "c7f67dd0bfa500d3b659537f31c17948753a1fded65d55f42dee215bccd5945b"},
    {3020u, 1104u, 672u, 625u, 496624u, 0u, 7u, 64592u,
     "Media/scene/chapter3/scene3020.scn",
     "28b411bd1b801d75b0c3fa199ffc417145ff7c410aa346c0eda461bc52c87b4c", "ad4db79de4f10e584d44ad92ce129af9aff030c18c3d8cdf7c41df5570f2ac3c",
     "aadba21a4b4f1b0ac66a9ff2fc93738060b8d8ea2c505f6e9d81831abdd84194", "dc3fcfe5e654a692dc0e1e56e9bfb7e04b5b11da5bee0beea7559aa834c9a59a"},
    {3030u, 1106u, 674u, 627u, 480272u, 0u, 7u, 71632u,
     "Media/scene/chapter3/scene3030.scn",
     "4f8af388ff41297ab5cb309b428037cb28de33c54351755948e653114156cbfb", "5a0967dbfbfce91dd08a6fca69d955a5d4a0549d6a10bb87de46257d4e8f8418",
     "ff63fe5126803aa56a280c3493f632f29215d2fc84e84ffbc5960df954fec8e6", "1c898ce1b23acac14a527e71db5f7bce0eef74444437ae4f8d07a7e06172160b"},
    {3060u, 1112u, 680u, 633u, 519440u, 0u, 7u, 58096u,
     "Media/scene/chapter3/scene3060.scn",
     "b2b702e930362c4c7c3295767b679fd93bc4b84c051d18f48cedd33cdf642efb", "864be6cd408a11825f2e0f70baec8090fd635a252294af6a1601730a4133dae9",
     "963cc5650879ea034bb8bd134f4c26bdffe19708a3e7d9b3e3c02298be08be23", "aef1c2993b21f9731c5d3f65dbd6813ccb957398c111cbdf3a527f5c131e1173"},
    {3070u, 1114u, 682u, 635u, 580128u, 0u, 8u, 91888u,
     "Media/scene/chapter3/scene3070.scn",
     "d3dd54d96022c8097bde57a36db853dd6721a97abbbb6205ebd4efcbdb43b0b9", "4166f7767a705b69dda406e62148c30cd518bb9fe2ad696b150bf7a56520368a",
     "fd6212fdf6ee7242bd42ffe915ccb0cb91c8d91b5d0c34f7ef7733f6f6c1d265", "6b1a48d4efc47b90113fd8f8c6f73c164bb04e69f41ffecc85b847bff0d5f4df"},
    {4011u, 1128u, 696u, 649u, 756128u, 0u, 6u, 123792u,
     "Media/scene/chapter4/scene4011.scn",
     "eb4742b4cb87f0cbb1e95df2c1dd15b9530dc13d993a8fa66277968af4119fa0", "3d0617f72311ec02822ed320b4e61177e6d4e05087cc967755ef8e304b92dea4",
     "c5c85429317b79042cd55249158d80cce79bc2e7b3efc62b131120695d0bd5cd", "e15882b1ccae638c95e87d9c405a6b67b963d77fed0a4e9a235fed0691b482e1"},
    {4020u, 1130u, 698u, 651u, 289120u, 0u, 6u, 59344u,
     "Media/scene/chapter4/scene4020.scn",
     "4bf39bfb1decf44a699b11d0d70ab17693380e405f4b670360bc0b68be2d27ad", "f01b74c40be821201c2d326043bfaef68e1a771031d3ab9a752b819266a9402a",
     "b86ced3aecf59cd5b91f1b582848af9ced44dc7c4ba86a3aa36df46064728b7c", "425e3cddbc5d741f431091a6bf20658a24ab81274774159a150ad1bc2895ae34"},
    {4030u, 1132u, 700u, 653u, 174544u, 0u, 8u, 68064u,
     "Media/scene/chapter4/scene4030.scn",
     "41b837d2055e84e55055818659848bdca286390d76b302888d944f566fada775", "573849189a4fcbe95c2b0dfc3d0cef5278f7d634b1bb8d9e11aeebee414ed2f2",
     "42792622ba611630a0601d662d747c86eea619babff690b047e3efa245c25090", "7e074a63b374361777c51fbefeee2863b9938448df8bdd29192a2b153b15a8d7"},
    {4040u, 1136u, 704u, 657u, 159824u, 0u, 6u, 47888u,
     "Media/scene/chapter4/scene4040.scn",
     "e112d41ed4507e09331283c7ab4e40b8a757e4cda30f7bef2b7a463ca1fc05c2", "ec0f63c86c00b0acecd1d73414f8ea48f4a46f238c4a7739aa3aa64d01fae100",
     "d6b3d297bec157190525d73a4acb695525ae0c59e3b557b57eb650d6c937d65b", "0bc1e6a467979f7a82786cd7e5ef2dbd1d792310e3576a3cc3de9dbfd2aa7217"},
    {4042u, 1140u, 708u, 661u, 81056u, 0u, 6u, 53824u,
     "Media/scene/chapter4/scene4042.scn",
     "d340819a3212c63ac4a5b11ba74bccec97b2b1f8c21379a3ccfc6a1dcc059a47", "fcf063e98d6db1d57abdeb0552516ae536cb67082e985203968783143bbbf58e",
     "39ae6aa8304e5ad74c11d0a4e217759dd865af5d32905fc982488bda3a5584e0", "c63b1c0a2d3ea5b02422bc53b18852846620c68239899de42413ab3449d6d286"},
    {4050u, 1142u, 710u, 663u, 618080u, 0u, 8u, 94960u,
     "Media/scene/chapter4/scene4050.scn",
     "492ef17e9f0a343709e6dbe1fe38b05cfe7eeb62f118b63606d81c027b8557a3", "b7f549ecbfb216e762eb1ac2b9d7a541de496b5592ec97c3d8c2e9a6a61e37bf",
     "4747d16c7c0580c35646bd220b224959431124565dfb86c6b1d09c1ce82b6f71", "886c02cff8dceac6cce9d80a02b45560834f4c3501bbdcc1c9ff3e7086a6bd08"},
    {4070u, 1146u, 714u, 667u, 379680u, 0u, 7u, 54992u,
     "Media/scene/chapter4/scene4070.scn",
     "e2a7d8cf6bd930ac54c26045fb736decda8f21c4a3924da3638c6355b63801c1", "7555c1265572bd6e107ce9f5bbcfeec69b9b100803314bf819055710823ca106",
     "077f9f0da39dae5c7a4422c0c29302c50984c170f9e11ce046a7b7556b8d8f18", "d21f41dbd7c420421f6054853724182c2297ed0ec0d03e185df294e80cc1b442"},
    {4900u, 1162u, 730u, 683u, 98128u, 0u, 5u, 35776u,
     "Media/scene/special/scene4900.scn",
     "f2ae67a0fc04aa0eae9b8c1d05e026262ad1fdbf739292c44d3addf9f00888aa", "08bbc8d10547c4030d4f7dbc9c5d2dd81311f992c5c45f9564a22da83223af23",
     "198543cb72de67fb21a1ce91a3ecfa5ef1c0e3a12de1fb764e008434c0fe5e1a", "9efdabbab1689c2e524faf23ba732742ba02503aa229c787b98fbecaa8ec6104"},
    {4901u, 1164u, 732u, 685u, 153984u, 0u, 5u, 35776u,
     "Media/scene/special/scene4901.scn",
     "85bb7272c8633389d7553d170f647d7ef0cd67882cd14cf48773c4a9bd490518", "08bbc8d10547c4030d4f7dbc9c5d2dd81311f992c5c45f9564a22da83223af23",
     "e768c82bb6c7941627746b917433031af6f71f925bbe424c95f9c5b08f368fdf", "9efdabbab1689c2e524faf23ba732742ba02503aa229c787b98fbecaa8ec6104"},
}};

static_assert(Sources.size() == MikuSceneMimeSourceCount);

struct ActorEntry
{
    std::string_view name;
    std::span<const std::uint8_t> bytes;
};

struct PreparedState
{
    bool available = false;
    std::vector<Bytes> groups;
    std::array<std::size_t, MikuSceneMimeSourceCount> scene_groups{};
    std::map<std::string, std::size_t> groups_by_hash;
};

PreparedState& State()
{
    static PreparedState state;
    return state;
}

std::uint32_t Le32(const std::uint8_t* bytes)
{
    return std::uint32_t(bytes[0]) | std::uint32_t(bytes[1]) << 8 |
           std::uint32_t(bytes[2]) << 16 | std::uint32_t(bytes[3]) << 24;
}

bool SpanFits(std::size_t offset, std::size_t length, std::size_t total)
{
    return offset <= total && length <= total - offset;
}

std::string SceneFailure(const MikuSceneMimeSource& source, std::string_view detail)
{
    return "Xbox scene " + std::to_string(source.scene) + ": " + std::string(detail);
}

bool Fail(std::string* error, std::string message)
{
    if (error != nullptr)
        *error = std::move(message);
    return false;
}

bool MatchesHash(std::span<const std::uint8_t> bytes, std::string_view expected)
{
    return expected.size() == 64 &&
           MikuPanFonts::HashBytes(bytes.data(), bytes.size()) == expected;
}

bool ReadAddressEntries(std::span<const std::uint8_t> data,
                        std::vector<std::span<const std::uint8_t>>& entries)
{
    if (data.size() < 16)
        return false;

    const std::uint32_t count = Le32(data.data());
    if (count == 0 || count > 32)
        return false;

    const std::size_t table_bytes = std::size_t(count) * 4;
    if (!SpanFits(16, table_bytes, data.size()))
        return false;

    std::vector<std::uint32_t> offsets(count);
    for (std::size_t i = 0; i < offsets.size(); ++i)
    {
        offsets[i] = Le32(data.data() + 16 + i * 4);
        if (offsets[i] < 16 + table_bytes || offsets[i] > data.size())
            return false;
        if (i != 0 && offsets[i] <= offsets[i - 1])
            return false;
    }

    entries.clear();
    entries.reserve(offsets.size());
    for (std::size_t i = 0; i < offsets.size(); ++i)
    {
        const std::size_t end = i + 1 < offsets.size() ? offsets[i + 1] : data.size();
        entries.emplace_back(data.data() + offsets[i], end - offsets[i]);
    }
    return true;
}

bool ReadActorTable(std::span<const std::uint8_t> section, std::vector<ActorEntry>& actors)
{
    std::vector<std::span<const std::uint8_t>> entries;
    if (!ReadAddressEntries(section, entries) || entries.size() < 2 ||
        entries.size() - 1 > MaximumActorCount)
        return false;

    const std::size_t actor_count = entries.size() - 1;
    if (entries[0].size() < actor_count * 4)
        return false;

    actors.clear();
    actors.reserve(actor_count);
    for (std::size_t i = 0; i < actor_count; ++i)
    {
        const std::uint8_t* name = entries[0].data() + i * 4;
        for (unsigned j = 0; j < 4; ++j)
        {
            if (name[j] < 0x20 || name[j] > 0x7e)
                return false;
        }
        if (name[0] != 'm')
            return false;

        const std::string_view view(reinterpret_cast<const char*>(name), 4);
        if (std::ranges::any_of(actors, [view](const ActorEntry& actor) {
                return actor.name == view;
            }))
            return false;
        actors.push_back({view, entries[i + 1]});
    }
    return true;
}

bool ValidateMimeLeaf(std::span<const std::uint8_t> leaf)
{
    if (leaf.size() < 32 || (leaf.size() & 3) != 0)
        return false;

    const std::uint8_t* bytes = leaf.data();
    if (Le32(bytes) != MimeMagic || Le32(bytes + 4) != 0)
        return false;

    const std::uint32_t keys = Le32(bytes + 8);
    const std::uint32_t frames = Le32(bytes + 12);
    const std::uint32_t part = Le32(bytes + 16);
    const std::uint32_t flags = Le32(bytes + 20);
    if (keys == 0 || keys > (leaf.size() - 32) / 8 || part >= 10)
        return false;

    for (std::uint32_t key = 0; key < keys; ++key)
    {
        const std::uint32_t wave = Le32(bytes + 32 + std::size_t(key) * 8);
        const std::uint32_t key_offset = Le32(bytes + 36 + std::size_t(key) * 8);
        if ((flags & 1) == 0 && !SpanFits(wave, std::size_t(frames) * 4, leaf.size()))
            return false;
        if (!SpanFits(key_offset, 16, leaf.size()))
            return false;

        const std::uint32_t blocks = Le32(bytes + key_offset);
        if (blocks > (leaf.size() - key_offset - 16) / 16)
            return false;

        std::size_t block = key_offset + 16;
        for (std::uint32_t index = 0; index < blocks; ++index)
        {
            if (!SpanFits(block, 16, leaf.size()))
                return false;

            const std::uint32_t count = Le32(bytes + block);
            const std::uint32_t target = Le32(bytes + block + 4);
            if (count == 0 ||
                target > std::numeric_limits<std::uint32_t>::max() - count ||
                !SpanFits(block + 16, std::size_t(count) * 16, leaf.size()))
                return false;
            block += 16 + std::size_t(count) * 16;
        }
    }
    return true;
}

bool ValidateMimeGroup(std::span<const std::uint8_t> group,
                       const MikuSceneMimeSource& source,
                       std::string& error)
{
    if (group.size() < 16)
        return Fail(&error, SceneFailure(source, "the m000 MIME PAK has no header."));

    const std::uint32_t count = Le32(group.data());
    if (count == 0 || count > MaximumMimeRecordCount || count != source.mime_count)
    {
        return Fail(&error, SceneFailure(source,
            "the m000 MIME PAK record count does not match the prepared manifest."));
    }

    std::size_t at = 16;
    for (std::uint32_t index = 0; index < count; ++index)
    {
        if (!SpanFits(at, 16, group.size()))
            return Fail(&error, SceneFailure(source, "the m000 MIME PAK has a truncated leaf header."));

        const std::uint32_t length = Le32(group.data() + at);
        at += 16;
        if (length < 32 || (length & 3) != 0 || !SpanFits(at, length, group.size()))
        {
            return Fail(&error, SceneFailure(source,
                "the m000 MIME PAK has an invalid leaf size."));
        }
        if (!ValidateMimeLeaf(group.subspan(at, length)))
        {
            return Fail(&error, SceneFailure(source,
                "the m000 MIME PAK has an invalid MIME leaf at index " +
                std::to_string(index) + "."));
        }
        at += length;
    }

    const std::size_t tail = group.size() - at;
    if (tail != 0 && tail != 16 && tail != 32)
        return Fail(&error, SceneFailure(source, "the m000 MIME PAK has an unexpected tail size."));
    if (!std::ranges::all_of(group.subspan(at), [](std::uint8_t byte) {
            return byte == 0xff;
        }))
    {
        return Fail(&error, SceneFailure(source, "the m000 MIME PAK tail is not FF padding."));
    }
    return true;
}

} // namespace

std::span<const MikuSceneMimeSource> MikuSceneMimeSources()
{
    return Sources;
}

const MikuSceneMimeSource* FindMikuSceneMimeSource(std::uint32_t scene)
{
    const auto found = std::ranges::find_if(Sources, [scene](const MikuSceneMimeSource& source) {
        return source.scene == scene;
    });
    return found == Sources.end() ? nullptr : &*found;
}

bool ExtractMikuSceneMimeGroup(std::span<const std::uint8_t> scene,
                               const MikuSceneMimeSource& source,
                               std::vector<std::uint8_t>& group,
                               std::string* error)
{
    if (error != nullptr)
        error->clear();
    group.clear();

    if (scene.size() != source.xbox_scene_bytes)
    {
        return Fail(error, SceneFailure(source,
            "the source length does not match the prepared XDVDFS entry length."));
    }
    if (!MatchesHash(scene, source.xbox_scene_sha256))
        return Fail(error, SceneFailure(source,
            "the complete source SHA-256 does not match the prepared contract."));

    std::vector<std::span<const std::uint8_t>> sections;
    if (!ReadAddressEntries(scene, sections) || sections.size() != SceneSectionCount)
    {
        return Fail(error, SceneFailure(source,
            "the source does not have the prepared nine-section SCN address table."));
    }

    std::vector<ActorEntry> motion;
    std::vector<ActorEntry> mime;
    if (!ReadActorTable(sections[ActorMotionSectionIndex], motion))
        return Fail(error, SceneFailure(source, "the actor motion table is invalid."));
    if (!ReadActorTable(sections[ActorMimeSectionIndex], mime))
        return Fail(error, SceneFailure(source, "the actor MIME table is invalid."));

    if (std::size_t(source.actor_slot) >= motion.size() ||
        motion[source.actor_slot].name != "m000")
    {
        return Fail(error, SceneFailure(source,
            "m000 is not in the prepared actor slot of the motion table."));
    }

    const auto found = std::ranges::find_if(mime, [](const ActorEntry& actor) {
        return actor.name == "m000";
    });
    if (found == mime.end())
        return Fail(error, SceneFailure(source, "the source has no m000 MIME actor."));

    const std::span<const std::uint8_t> bytes = found->bytes;
    if (bytes.size() != source.group_bytes)
    {
        return Fail(error, SceneFailure(source,
            "the m000 MIME group length does not match the prepared contract."));
    }
    if (!MatchesHash(bytes, source.group_sha256))
        return Fail(error, SceneFailure(source,
            "the m000 MIME group SHA-256 does not match the prepared contract."));

    std::string group_error;
    if (!ValidateMimeGroup(bytes, source, group_error))
    {
        if (error != nullptr)
            *error = std::move(group_error);
        return false;
    }

    group.assign(bytes.begin(), bytes.end());
    return true;
}

ComponentImportResult PrepareMikuSceneMimeSources(
    const std::filesystem::path& binary,
    const std::filesystem::path& cache_directory,
    std::string* error)
{
    PreparedState& state = State();
    state = {};
    if (error != nullptr)
        error->clear();

    std::vector<ComponentSourceFile> files;
    files.reserve(Sources.size());
    for (const MikuSceneMimeSource& source : Sources)
    {
        files.push_back({source.xbox_path, source.xbox_scene_bytes,
                         source.xbox_scene_sha256});
    }

    const ComponentImportResult result = PrepareVerifiedComponentFiles(
        binary, cache_directory, files, JapaneseXboxExecutableSize,
        JapaneseXboxExecutableSha256, error);
    if (result != ComponentImportResult::Cached &&
        result != ComponentImportResult::Imported)
    {
        return result;
    }

    state.groups.reserve(Sources.size());
    for (std::size_t index = 0; index < Sources.size(); ++index)
    {
        const MikuSceneMimeSource& source = Sources[index];
        auto scene = ReadVerifiedComponentSource(binary, cache_directory, files,
                                                 source.xbox_path);
        if (!scene)
        {
            if (error != nullptr)
            {
                *error = "The imported Xbox scene source failed size/SHA-256 revalidation: " +
                         std::string(source.xbox_path);
            }
            state = {};
            return ComponentImportResult::InvalidSource;
        }

        std::vector<std::uint8_t> group;
        std::string local_error;
        if (!ExtractMikuSceneMimeGroup(*scene, source, group,
                                       error != nullptr ? error : &local_error))
        {
            state = {};
            return ComponentImportResult::InvalidSource;
        }

        const auto [found, inserted] = state.groups_by_hash.try_emplace(
            std::string(source.group_sha256), state.groups.size());
        if (inserted)
            state.groups.push_back(std::move(group));
        state.scene_groups[index] = found->second;
    }

    state.available = true;
    return result;
}

ComponentImportResult PrepareMikuSceneMimeSources(
    const std::filesystem::path& binary,
    std::string* error)
{
    return PrepareMikuSceneMimeSources(
        binary,
        binary / std::filesystem::path(std::string(MikuSceneMimeSourceCacheRelativePath)),
        error);
}

bool MikuSceneMimeSourcesPrepared()
{
    return State().available;
}

std::span<const std::uint8_t> PreparedMikuSceneMimeGroup(std::uint32_t scene)
{
    const PreparedState& state = State();
    if (!state.available)
        return {};
    for (std::size_t index = 0; index < Sources.size(); ++index)
    {
        if (Sources[index].scene == scene)
        {
            if (state.scene_groups[index] >= state.groups.size())
                return {};
            return state.groups[state.scene_groups[index]];
        }
    }
    return {};
}

std::span<const std::uint8_t> PreparedMikuSceneMimeGroupByHash(
    std::string_view group_sha256)
{
    const PreparedState& state = State();
    if (!state.available)
        return {};
    const auto found = state.groups_by_hash.find(std::string(group_sha256));
    if (found == state.groups_by_hash.end() || found->second >= state.groups.size())
        return {};
    return state.groups[found->second];
}

std::size_t PreparedMikuSceneMimeGroupCount()
{
    const PreparedState& state = State();
    return state.available ? state.groups.size() : 0;
}
} // namespace MikuPan::Xbox
