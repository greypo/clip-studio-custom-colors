/* Roles worked out from CSP's own dark and light palettes. */
enum { K_FIXED, K_BG, K_TEXT, K_ACCENT, K_SEL };
#define ID_BG 1
#define ID_TEXT 7
#define ID_ACCENT 8
#define ID_MAX 8
static const WCHAR *kindName[] = { L"special (kept as is)", L"background", L"text / icon", L"accent", L"highlight" };
typedef struct { BYTE kind; } Info;
#define F {K_FIXED}
#define P {K_BG}
#define T {K_TEXT}
#define A {K_ACCENT}
#define S {K_SEL}
static const Info info[] = { F,
 /* 1*/P,T,P,P,P, P,T,A,T,P, /*11*/T,P,F,S,P, S,T,T,P,P, /*21*/P,P,P,T,P, T,P,S,P,P,
 /*31*/S,S,S,T,T, P,P,T,T,A, /*41*/S,A,A,F,A, A,S,F,S,T, /*51*/P,A,P,P,P, A,F,A,F,P,
 /*61*/T,P,T,P,T, T,T,F,F,F, /*71*/F,T,P,F,F, T,P };
#undef F
#undef P
#undef T
#undef A
#undef S
#define NINFO ((int)(sizeof info / sizeof *info))
typedef struct { const WCHAR *name; UINT32 c[3]; } Preset;   /* background, text, accent (RRGGBB) */
static const Preset presets[] = {
 { L"CSP default", { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF } },
 { L"Midnight blue", { 0x1F2A44, 0xDCE6F5, 0x5B9DFF } },
 { L"Deep ocean", { 0x12303D, 0xD6EDF2, 0x2FB4CF } },
 { L"Navy and gold", { 0x1B2238, 0xEFE6CE, 0xD9B04A } },
 { L"Slate", { 0x2E3640, 0xDEE5EC, 0x7AA7D1 } },
 { L"Arctic night", { 0x2E3440, 0xE5E9F0, 0x88C0D0 } },
 { L"Forest", { 0x24352B, 0xE0EBDD, 0x6FBF73 } },
 { L"Moss", { 0x2F3324, 0xE8E9D6, 0xA8B84B } },
 { L"Emerald night", { 0x123329, 0xD5F0E4, 0x2ECC8F } },
 { L"Cyber teal", { 0x0F1F24, 0xD2F5EE, 0x19E3C2 } },
 { L"Solar dark", { 0x073642, 0xD5DEDC, 0x2AA198 } },
 { L"Plum", { 0x35263F, 0xEFE3F5, 0xC583E8 } },
 { L"Grape soda", { 0x2B2150, 0xE6E0FA, 0x9A7BFF } },
 { L"Violet dusk", { 0x3A3350, 0xECE7F7, 0xB59CF0 } },
 { L"Vampire", { 0x282A36, 0xF8F8F2, 0xBD93F9 } },
 { L"Dark rose", { 0x40242E, 0xF7E1E8, 0xF0709A } },
 { L"Berry", { 0x3B1730, 0xF8DDEB, 0xE94FA0 } },
 { L"Neon pink", { 0x1D1A24, 0xF4E6F0, 0xFF4FB0 } },
 { L"Dusty mauve", { 0x4A3A45, 0xF3E6EC, 0xD993B4 } },
 { L"Wine", { 0x3A1820, 0xF3DDE0, 0xD9546A } },
 { L"Ember", { 0x2E1F1B, 0xF3E3DA, 0xFF7A45 } },
 { L"Coffee", { 0x3A2D25, 0xF0E4D6, 0xD99A5B } },
 { L"Dark chocolate", { 0x2A1E19, 0xEBDDD0, 0xC58B62 } },
 { L"Near black", { 0x17181A, 0xD5D7DA, 0x4C9BE8 } },
 { L"Sakura", { 0xF7DDE4, 0x4A2B35, 0xE0678D } },
 { L"Bubblegum", { 0xFFD1E3, 0x4D2238, 0xF0529C } },
 { L"Baby pink", { 0xFCE8EE, 0x4B2F39, 0xEE8FB0 } },
 { L"Strawberry milk", { 0xFBE3E3, 0x4A2626, 0xE5646E } },
 { L"Rose gold", { 0xF0D5CC, 0x4A2F28, 0xC9786A } },
 { L"Peach", { 0xFDE0CF, 0x4B3022, 0xF08A5D } },
 { L"Coral reef", { 0xFBD5CB, 0x4A2620, 0xF2685A } },
 { L"Lilac", { 0xE9DDF5, 0x39294A, 0x9B6DD6 } },
 { L"Lavender", { 0xDFDFF5, 0x2B2D4A, 0x7278D8 } },
 { L"Cream", { 0xF3E9D2, 0x43382A, 0xC98A3B } },
 { L"Lemon", { 0xFAF3C0, 0x423D1C, 0xD4A91E } },
 { L"Matcha", { 0xDDE7C7, 0x2F3A20, 0x7FA043 } },
 { L"Mint", { 0xDCEFE6, 0x233B31, 0x35A57C } },
 { L"Sky", { 0xD6E9F8, 0x1F3547, 0x3C93D6 } },
 { L"Aqua", { 0xD0EEEE, 0x1B3B3C, 0x23A3A8 } },
 { L"Paper", { 0xF4F1EA, 0x35322C, 0x8A7F6B } },
 { L"Cloud grey", { 0xE3E7EB, 0x2B3137, 0x5E87B0 } },
};
#define NPRESET ((int)(sizeof presets / sizeof *presets))
