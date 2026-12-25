#include "test_harness.hpp"

#include "lm/gru_lm.hpp"
#include "lm/language_model.hpp"
#include "lm/lm_store.hpp"
#include "lm/tokenizer.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace nexus::lm;

namespace {

/// Small but repetitive corpus: enough structure for a tiny model to learn.
std::string corpus() {
    return "el perro es un animal mamifero que vive con las personas. "
           "el gato es un animal mamifero que vive con las personas. "
           "el caballo es un animal mamifero que vive en el campo. "
           "el perro come pienso y el gato come pescado. "
           "las personas cuidan a los animales y los animales viven con las personas. "
           "el perro ladra y el gato maulla y el caballo relincha. ";
}

std::string temp_db(const std::string& name) {
    const auto dir = std::filesystem::temp_directory_path() / "nexus_lm_tests";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return (dir / name).string();
}

}  // namespace

NEXUS_TEST(lm_tokenizer_splits_and_roundtrips) {
    Tokenizer tok;
    tok.fit(corpus(), 200, 1);
    CHECK(tok.size() > 20);

    const std::vector<int> ids = tok.encode("El perro come pienso.", true, true);
    CHECK(ids.front() == Tokenizer::kBOS);
    CHECK(ids.back() == Tokenizer::kEOS);
    const std::string decoded = tok.decode(ids);
    CHECK_MSG(decoded.find("perro") != std::string::npos, decoded);
    CHECK_MSG(decoded.find("pienso") != std::string::npos, decoded);

    const Tokenizer restored = Tokenizer::deserialize(tok.serialize());
    CHECK_EQ(restored.size(), tok.size());
    CHECK_EQ(restored.token(7), tok.token(7));
    CHECK(restored.encode("el gato", true, true) == tok.encode("el gato", true, true));
}

NEXUS_TEST(lm_gradient_check_matches_finite_differences) {
    // This is the test that makes the rest trustworthy: if the analytic
    // gradient did not match finite differences, training would be noise.
    LmConfig cfg;
    cfg.vocab = 6;
    cfg.dim = 3;
    cfg.hidden = 4;
    NeuralLM model(cfg, 4242);
    const double maxRel = model.gradient_check(1e-5);
    CHECK_MSG(maxRel < 1e-4, "error relativo máximo: " + std::to_string(maxRel));
}

NEXUS_TEST(lm_training_reduces_loss) {
    Tokenizer tok;
    tok.fit(corpus(), 120, 1);

    LmConfig cfg;
    cfg.dim = 16;
    cfg.hidden = 32;
    cfg.learningRate = 0.05;
    LanguageModel lm(tok, cfg, 7);

    const TrainReport report = lm.train(corpus(), /*epochs=*/12, /*window=*/12, /*maxSteps=*/400);
    CHECK(report.steps > 0);
    CHECK(report.finalLoss < report.initialLoss);
    CHECK_MSG(report.perplexity > 1.0 && report.perplexity < 60.0,
              "perplejidad: " + std::to_string(report.perplexity));
    // A model that learned nothing would sit at ln(vocab).
    CHECK(report.finalLoss < std::log(static_cast<double>(tok.size())));
}

NEXUS_TEST(lm_generates_text_after_training) {
    Tokenizer tok;
    tok.fit(corpus(), 120, 1);

    LmConfig cfg;
    cfg.dim = 16;
    cfg.hidden = 32;
    cfg.learningRate = 0.05;
    LanguageModel lm(tok, cfg, 11);
    lm.train(corpus(), 12, 12, 400);

    SampleOptions opts;
    opts.maxTokens = 12;
    opts.temperature = 0.7;
    opts.topK = 8;
    opts.seed = 99;
    const std::string out = lm.generate("el perro", opts);
    CHECK(!out.empty());
    CHECK_MSG(out.rfind("el perro", 0) == 0, out);
    CHECK(out.size() > std::string("el perro").size());
}

NEXUS_TEST(lm_serialize_roundtrip_is_exact) {
    Tokenizer tok;
    tok.fit(corpus(), 120, 1);

    LmConfig cfg;
    cfg.dim = 12;
    cfg.hidden = 16;
    LanguageModel lm(tok, cfg, 5);
    lm.train(corpus(), 3, 10, 60);

    const std::string blob = lm.serialize();
    CHECK(!blob.empty());

    const auto restored = LanguageModel::deserialize(blob);
    CHECK_MSG(restored.has_value(), "no se pudo deserializar el modelo");
    CHECK(restored->ready());
    CHECK_EQ(restored->vocab_size(), lm.vocab_size());

    SampleOptions opts;
    opts.maxTokens = 8;
    opts.temperature = 0.5;
    opts.topK = 5;
    opts.seed = 3;
    CHECK_EQ(restored->generate("el gato", opts), lm.generate("el gato", opts));
}

NEXUS_TEST(lm_store_persists_and_returns_latest) {
    const std::string dbPath = temp_db("lm_store_test.db");
    std::error_code ec;
    std::filesystem::remove(dbPath, ec);

    LmStore store;
    CHECK_MSG(store.open(dbPath), store.error());
    CHECK(store.ensure_schema());

    const std::int64_t first = store.save("blob-uno", 120, 4000, 500, 12.5, "prueba 1");
    CHECK(first > 0);
    const std::int64_t second = store.save("blob-dos", 130, 4100, 900, 9.1, "prueba 2");
    CHECK(second > first);

    const auto latest = store.latest();
    CHECK(latest.has_value());
    CHECK_EQ(latest->blob, std::string("blob-dos"));
    CHECK_EQ(latest->vocab, static_cast<std::size_t>(130));
    CHECK_EQ(latest->tokensSeen, static_cast<std::uint64_t>(900));
    CHECK_NEAR(latest->perplexity, 9.1, 1e-9);
    CHECK_EQ(store.count(), static_cast<std::int64_t>(2));

    const auto byId = store.by_id(first);
    CHECK(byId.has_value());
    CHECK_EQ(byId->blob, std::string("blob-uno"));
    store.close();
}

NEXUS_TEST(lm_store_accepts_a_real_model_blob) {
    Tokenizer tok;
    tok.fit(corpus(), 100, 1);
    LmConfig cfg;
    cfg.dim = 8;
    cfg.hidden = 8;
    LanguageModel lm(tok, cfg, 3);
    lm.train(corpus(), 2, 8, 30);

    const std::string path = temp_db("lm_store_real.db");
    std::error_code ec;
    std::filesystem::remove(path, ec);

    LmStore store;
    CHECK(store.open(path));
    const std::int64_t id = store.save(lm.serialize(), lm.vocab_size(), lm.parameter_count(),
                                        lm.tokens_seen(), 10.0, "real");
    CHECK(id > 0);

    const auto rec = store.latest();
    CHECK(rec.has_value());
    const auto restored = LanguageModel::deserialize(rec->blob);
    CHECK_MSG(restored.has_value(), "blob real no deserializa");
    CHECK_EQ(restored->vocab_size(), lm.vocab_size());
    store.close();
}
