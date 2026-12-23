#include "../../external/owned-renderer/Source/portrait_composition_diagnostics.h"

static bool check_frame_cache(owned::portrait_composition::Key key)
{
    using namespace owned;
    portrait_composition::FrameCache cache;
    // Aliasing references let us test ownership without creating a GPU device.
    const auto make_texture = [] {
        auto owner = std::make_shared<int>();
        return D3D12TextureRef(owner, reinterpret_cast<D3D12Texture *>(owner.get()));
    };
    auto primary = make_texture();
    auto secondary = make_texture();
    D3D12TextureRef output;
    int calls = 0, hits = 0;
    auto resolve = [&](const portrait_composition::Key *candidate, HRESULT result = S_OK) {
        output.reset();
        return cache.resolve(
            candidate, primary, secondary, output,
            [&] {
                ++calls;
                if (result == S_OK)
                    output = make_texture();
                return result;
            },
            [&] { ++hits; });
    };
    for (int i = 0; i < 18; ++i)
        if (resolve(&key) != S_OK || !output)
            return false;
    if (calls != 1 || hits != 17)
        return false;
    std::weak_ptr<D3D12Texture> first = output;
    auto changed = key;
    ++changed.surfaces.secondary_generation;
    for (HRESULT error : { E_FAIL, E_PENDING, S_FALSE })
        if (resolve(&changed, error) != error || first.expired())
            return false;
    if (resolve(nullptr) != S_OK || resolve(&key) != S_OK || output != first.lock() || hits != 18 ||
        calls != 5)
        return false;
    if (resolve(&changed) != S_OK || !first.expired() || calls != 6)
        return false;
    ++changed.secondary.levels;
    if (resolve(&changed) != S_OK || calls != 7)
        return false;
    secondary = make_texture();
    if (resolve(&changed) != S_OK || calls != 8)
        return false;
    cache.clear(); // Beginning the next frame.
    if (resolve(&changed) != S_OK || calls != 9)
        return false;
    std::weak_ptr<D3D12Texture> final_output = output;
    std::weak_ptr<D3D12Texture> final_input = primary;
    primary.reset();
    secondary.reset();
    output.reset();
    if (final_output.expired() || final_input.expired())
        return false;
    cache.clear(); // Device teardown.
    return final_output.expired() && final_input.expired();
}

int main(int argc, char **)
{
    using namespace owned::portrait_composition;
    if (!SetEnvironmentVariableW(L"EI_PORTRAIT_COMPOSITION", L"1") ||
        !SetEnvironmentVariableW(L"EI_PORTRAIT_TIMELINE", L"1"))
        return 8;
    Sample sample;
    auto &figure = sample.counts(Path::figure, Context::portrait);
    auto &records = sample.counts(Path::records, Context::portrait);
    Key key{ { 10, 1, 20, 1 },
             { 256, 128, 9, DXGI_FORMAT_R8G8B8A8_UNORM },
             { 128, 64, 1, DXGI_FORMAT_R8G8B8A8_UNORM } };
    if (!check_frame_cache(key))
        return 10;

    sample.begin_frame(1);
    sample.successful_composition(Path::figure, figure, key, 100);
    sample.begin_frame(1);
    sample.successful_composition(Path::figure, figure, key, 200);
    sample.successful_composition(Path::figure, figure, key, 300);
    if (figure.extended.previous != 1 || figure.extended.previous_ns != 200 ||
        figure.extended.same != 1 || figure.extended.same_ns != 300)
        return 1;

    auto full_mips = key;
    full_mips.secondary.levels = 8;
    sample.successful_composition(Path::figure, figure, full_mips, 400);
    if (figure.base.same != 2 || figure.extended.same != 1 || figure.shape_changes != 1)
        return 2;
    sample.successful_composition(Path::figure, figure, key, 450);
    if (figure.extended.same != 2 || figure.one_entry != 1 || figure.one_entry_ns != 300)
        return 9;
    ++key.surfaces.primary_generation;
    sample.successful_composition(Path::figure, figure, key, 500);
    if (figure.generation_changes != 1 || figure.base.same != 3 || figure.peak_keys != 3 ||
        figure.peak_raw_bytes != 3 * key.output_bytes())
        return 3;
    sample.successful_composition(Path::records, records, key, 600);
    if (records.base.same || records.base.previous)
        return 4;

    sample.begin_frame(2);
    sample.successful_composition(Path::figure, figure, key, 700);
    sample.begin_frame(2);
    sample.begin_frame(2);
    sample.successful_composition(Path::figure, figure, key, 800);
    if (figure.extended.previous != 1 || figure.extended.same != 2 || figure.one_entry != 1)
        return 5;

    for (std::uint64_t id = 100; id < 356; ++id)
    {
        key.surfaces.primary = id;
        sample.successful_composition(Path::figure, figure, key, 900);
    }
    if (figure.peak_keys != 256 || figure.dropped_keys != 1)
        return 6;

    const auto format_check = [&] {
        Request missing(&sample, Path::records, false);
        Request hit(&sample, Path::records, false);
        hit.stock_hit();
    };
    format_check();
    const auto &world = sample.counts(Path::records, Context::world);
    if (world.requests != 2 || world.hits != 1 || world.unavailable != 1)
        return 7;
    if (argc > 1)
    {
        const MissionScope draw;
        sample.write();
        std::printf("portrait timeline pid=%lu\n", GetCurrentProcessId());
    }
    std::printf("portrait composition counters OK, state_bytes=%zu, sample_texture_bytes=%llu\n",
                sizeof(Sample), key.output_bytes());
    return 0;
}
