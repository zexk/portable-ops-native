// Usage: test-voice-movie PO+_US.iso PO+_JP.iso
//    or: test-voice-movie --plus PO+_US.iso PO+_JP.iso PO+_EU.iso
//    or: test-voice-movie PO_US.iso PO_JP.iso PO_EU.iso
// Link iso_image.cpp, psmf_header.cpp, psmf_demuxer.cpp, avc_decoder.cpp and
// atrac_decoder.cpp with -ffunction-sections -fdata-sections -Wl,--gc-sections.
#include "../common/host/voice_language.hpp"
#include "hle/hle_psmfplayer.cpp"

#include <cassert>
#include <cstdio>

namespace {
constexpr auto kTrailer = "disc0:/PSP_GAME/USRDIR/MPG/MPOPlus_PV_J.PMF";
constexpr auto kNarration = "disc0:/PSP_GAME/USRDIR/MPG/MPOPlus_op_telop_J.PMF";
portablekit::IsoImage *active_disc;
bool wrong_timeline;
bool story_movie_mode;

std::optional<std::size_t> donor_audio(std::string_view path, std::uint64_t offset, std::span<std::uint8_t> out) {
    if (wrong_timeline && path == kTrailer)
        return mgs::voice_language::read_donor_movie(mgs::voice_language::movie_path(kNarration), offset, out);
    return mgs::voice_language::movie_audio(path, offset, out);
}

std::optional<std::size_t> donor_story_movie(std::string_view path, std::uint64_t offset,
                                             std::span<std::uint8_t> out) {
    return story_movie_mode ? mgs::voice_language::movie(path, offset, out) : std::nullopt;
}
}

namespace portablekit {
const GameProfile &game() {
    static const GameProfile profile{.read_movie = &donor_story_movie, .read_movie_audio = &donor_audio,
                                     .movie_audio_sync = &mgs::voice_language::movie_audio_sync};
    return profile;
}

std::int64_t read_guest_file(const std::string &path, std::uint64_t offset, std::uint8_t *out, std::size_t size) {
    const auto name = mgs::voice_language::movie_path(path);
    const auto entry = active_disc->find(name);
    if (!entry || offset >= entry->size) return 0;
    return active_disc->read(std::uint64_t(entry->lba) * IsoImage::kSectorSize + offset,
                             std::span(out, std::min<std::uint64_t>(size, entry->size - offset)));
}
}

static void test_story_movies(const char *const paths[]) {
    using namespace portablekit;
    auto &donor = mgs::voice_language::movie_disc;
    story_movie_mode = true;
    constexpr std::string_view root = "disc0:/PSP_GAME/USRDIR/MPG/";
    for (const auto [region, voice] : {std::pair{0, 1}, {1, 0}, {2, 1}, {1, 2}}) {
        IsoImage original(paths[region]);
        active_disc = &original;
        donor = std::make_unique<IsoImage>(paths[voice]);
        unsigned count = 0;
        for (const auto &name : original.list(std::string(root.substr(7)))) {
            const auto path = std::string(root) + name;
            const auto relative = mgs::voice_language::movie_path(path);
            const auto file = std::string_view(relative).substr(mgs::voice_language::kMovieDirectory.size());
            if (file.size() < 3 || file[0] != 's' || file[1] < '0' || file[1] > '9') continue;
            const auto entry = donor->find(relative);
            assert(entry && !entry->directory);
            std::array<std::uint8_t, 2048> actual{}, expected{};
            assert(read_guest_file(path, 0u, expected.data(), expected.size()) == 2048);
            assert(read_movie(path, 0u, actual) == 2048);
            const auto base_header = movie::parse_psmf_header(expected);
            const auto voice_header = movie::parse_psmf_header(actual);
            assert(base_header && voice_header && base_header->start_time == voice_header->start_time &&
                   base_header->end_time == voice_header->end_time);
            const std::uint64_t offset = entry->size / 2u;
            assert(read_movie(path, offset, actual) == static_cast<std::int64_t>(actual.size()));
            assert(donor->read(std::uint64_t(entry->lba) * 2048u + offset, expected) == expected.size());
            assert(actual == expected);
            assert(mgs::voice_language::movie(path, entry->size, actual) == 0u);
            Player player;
            assert(set_psmf(player, path) == 0 && player.video_streams == 1u && player.audio_streams == 1u);
            ++count;
        }
        assert(count == 24);
        std::array<std::uint8_t, 16> buffer{};
        assert(!mgs::voice_language::movie(std::string(root) + "oce_tel.pmf", 0, buffer));
        assert(!mgs::voice_language::movie(std::string(root) + "staffroll.pmf", 0, buffer));
        constexpr const char *regions[] = {"US", "JP", "EU"};
        std::printf("PO %s with %s voices: %u story movies use the donor disc\n",
                    regions[region], regions[voice], count);
    }
    donor.reset();
}

static void test_narration(const char *base_path, const char *donor_path,
                           const std::string &base_clip, const std::string &donor_clip) {
    using namespace portablekit;
    IsoImage base(base_path), voice(donor_path);
    auto &donor = mgs::voice_language::movie_disc;
    Player original, alternate, mixed;
    active_disc = &base;
    assert(set_psmf(original, base_clip) == 0 && !original.replacement_audio);
    active_disc = &voice;
    assert(set_psmf(alternate, donor_clip) == 0 && !alternate.replacement_audio);
    donor = std::make_unique<IsoImage>(donor_path);
    active_disc = &base;
    assert(set_psmf(mixed, base_clip) == 0 && mixed.replacement_audio && mixed.audio_sync.size() == 6u);
    for (const auto [audio_pts, video_pts] : mixed.audio_sync)
        assert(video_clock_pts(mixed.audio_sync, audio_pts) == video_pts);
    const auto &first_card = mixed.audio_sync[1], &first_fade = mixed.audio_sync[2];
    const auto halfway = (first_card.audio_pts + first_fade.audio_pts) / 2;
    assert(std::abs(video_clock_pts(mixed.audio_sync, halfway) -
                    (first_card.video_pts + first_fade.video_pts) / 2) <= 1);

    unsigned audio_frames = 0, video_frames = 0;
    for (;;) {
        active_disc = &voice;
        const auto expected = feed_audio(alternate).pop_audio();
        active_disc = &base;
        const auto actual = feed_audio(mixed).pop_audio();
        assert(bool(expected) == bool(actual));
        if (!expected) break;
        assert(expected->pts == actual->pts && expected->data == actual->data);
        ++audio_frames;
    }
    for (;;) {
        feed_movie(original, [&] { return original.stream.demuxer.video_ready(); });
        feed_movie(mixed, [&] { return mixed.stream.demuxer.video_ready(); });
        const auto expected = original.stream.demuxer.pop_video();
        const auto actual = mixed.stream.demuxer.pop_video();
        assert(bool(expected) == bool(actual));
        if (!expected) break;
        assert(expected->pts == actual->pts && expected->data == actual->data);
        ++video_frames;
    }
    assert(audio_frames > 200 && video_frames > 300);
    const auto audio_end_pts = static_cast<std::int64_t>(audio_frames) * kAudioSamples *
                               kTicksPerSecond / kAudioSampleRate;
    assert(audio_end_pts >= mixed.audio_sync.back().audio_pts);
    if (movie::AvcDecoder::available()) {
        mixed.stream.read = 0;
        mixed.stream.demuxer.reset();
        mixed.video = std::make_unique<movie::AvcDecoder>();
        assert(mixed.video->open());
        const auto at = video_clock_pts(mixed.audio_sync, halfway);
        advance_video(mixed, at);
        assert(mixed.picture && mixed.picture_pts <= at &&
               at - mixed.picture_pts <= 2 * movie::kVideoFrameTicks);
        advance_video(mixed, video_clock_pts(mixed.audio_sync, audio_end_pts));
        assert(mixed.video_ended);
    }
    std::printf("%s: %u original video frames, %u alternate narration audio frames\n",
                base_clip.c_str(), video_frames, audio_frames);
    donor.reset();
}

int main(int argc, char **argv) {
    using namespace portablekit;
    auto &donor = mgs::voice_language::movie_disc;
    if (argc == 4) {
        test_story_movies(argv + 1);
        return 0;
    }
    const bool plus_eu = argc == 5 && std::string_view(argv[1]) == "--plus";
    assert(argc == 3 || plus_eu);
    if (plus_eu) ++argv;
    for (int region = 1; region <= 2; ++region) {
        IsoImage base(argv[region]), other(argv[3 - region]);
        active_disc = &base;
        Player base_player, donor_player, mixed_player;
        assert(set_psmf(base_player, kTrailer) == 0 && !base_player.replacement_audio);
        active_disc = &other;
        assert(set_psmf(donor_player, kTrailer) == 0 && !donor_player.replacement_audio);
        donor = std::make_unique<IsoImage>(argv[3 - region]);
        active_disc = &base;
        assert(set_psmf(mixed_player, kTrailer) == 0 && mixed_player.replacement_audio);

        feed_movie(base_player, [&] { return base_player.stream.demuxer.video_ready(); });
        feed_movie(mixed_player, [&] { return mixed_player.stream.demuxer.video_ready(); });
        const auto base_picture = base_player.stream.demuxer.pop_video();
        const auto mixed_picture = mixed_player.stream.demuxer.pop_video();
        assert(base_picture && mixed_picture && base_picture->data == mixed_picture->data);
        assert(!mixed_player.stream.demuxer.audio_ready());

        unsigned frames = 0, different = 0;
        for (;;) {
            active_disc = &base;
            const auto original = feed_audio(base_player).pop_audio();
            const auto replacement = feed_audio(mixed_player).pop_audio();
            active_disc = &other;
            const auto alternate = feed_audio(donor_player).pop_audio();
            assert(bool(original) == bool(replacement) && bool(replacement) == bool(alternate));
            if (!original) break;
            assert(original->pts == replacement->pts && replacement->pts == alternate->pts);
            assert(replacement->data == alternate->data);
            different += original->data != replacement->data;
            ++frames;
        }
        assert(frames > 1000 && different > 0);
        assert(!mixed_player.replacement_audio->demuxer.video_ready());
        active_disc = &base;
        unsigned pictures = 1;
        for (;;) {
            feed_movie(base_player, [&] { return base_player.stream.demuxer.video_ready(); });
            feed_movie(mixed_player, [&] { return mixed_player.stream.demuxer.video_ready(); });
            const auto original = base_player.stream.demuxer.pop_video();
            const auto mixed = mixed_player.stream.demuxer.pop_video();
            assert(bool(original) == bool(mixed));
            if (!original) break;
            assert(original->data == mixed->data && original->pts == mixed->pts);
            ++pictures;
        }
        assert(pictures > 2800);
        std::printf("%s: %u video frames unchanged, %u audio frames from donor (%u differ)\n",
                    region == 1 ? "US with JP audio" : "JP with US audio", pictures, frames, different);
        wrong_timeline = true;
        assert(set_psmf(mixed_player, kTrailer) == 0 && !mixed_player.replacement_audio);
        wrong_timeline = false;
        donor.reset();
        test_narration(argv[region], argv[3 - region], kNarration, kNarration);
    }
    if (plus_eu) {
        constexpr auto root = "disc0:/PSP_GAME/USRDIR/MPG/naration_";
        for (const auto language : {"en", "fr", "gr", "it", "sp"})
            test_narration(argv[3], argv[2], std::string(root) + language + ".pmf", kNarration);
        test_narration(argv[2], argv[3], kNarration, std::string(root) + "en.pmf");
    }
}
