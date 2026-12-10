// GPU側で乱数を生成するためのユーティリティ
// rand3dTo3dは値を入れると擬似乱数を返す関数。同じseedからは同じ値が出る

// frac(sin(x) * scale) で散らす倍率
static const float kRandomSinScale = 143758.5453f;
// x・y・z の乱数を作る時に混ぜる向き
static const float3 kRandomDirectionX = float3(12.989f, 78.233f, 37.719f);
static const float3 kRandomDirectionY = float3(39.346f, 11.135f, 83.155f);
static const float3 kRandomDirectionZ = float3(73.156f, 52.235f, 09.151f);

float rand3dTo1d(float3 value, float3 dotDir)
{
    float3 smallValue = sin(value);
    float random = dot(smallValue, dotDir);
    random = frac(sin(random) * kRandomSinScale);
    return random;
}

float3 rand3dTo3d(float3 value)
{
    return float3(
        rand3dTo1d(value, kRandomDirectionX),
        rand3dTo1d(value, kRandomDirectionY),
        rand3dTo1d(value, kRandomDirectionZ)
    );
}

// 1つのCS内で複数回別々の乱数を取りたいケース向けのクラス
// 自分自身に代入し続けることで、呼び出すたびに別の値が出る
class RandomGenerator
{
    float3 seed;

    float3 Generate3d()
    {
        seed = rand3dTo3d(seed);
        return seed;
    }

    float Generate1d()
    {
        float result = rand3dTo1d(seed, kRandomDirectionX);
        seed.x = result;
        return result;
    }
};
