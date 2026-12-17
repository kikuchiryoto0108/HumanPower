// C++から来るデータ（頂点1つ分）
struct VSInput {
    float3 pos : POSITION; // 位置
    float4 color : COLOR;   // 色
};

// 頂点シェーダーからピクセルシェーダーへ渡すデータ
struct PSInput {
    float4 pos : SV_POSITION;   // 画面上の位置（必須）
    float4 color : COLOR;       // 色
};

// 頂点シェーダー：頂点1つごとに呼ばれる
PSInput VSMain(VSInput input) {
    PSInput output;
    output.pos = float4(input.pos, 1.0f);   // 後ろに1.0を足して4つにする
    output.color = input.color;             // 色はそのまま渡す
    return output;
}

// ピクセルシェーダー：1ピクセルごとに呼ばれる
float4 PSMain(PSInput input) : SV_TARGET {
    return input.color;     // 頂点から混ざって届いた色をそのまま塗る
}