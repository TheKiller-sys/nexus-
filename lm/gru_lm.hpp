#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nexus::lm {

struct LmConfig {
    int vocab{4};
    int dim{32};
    int hidden{64};
    double learningRate{1e-2};
    double beta1{0.9};
    double beta2{0.999};
    double epsilon{1e-8};
    double clipNorm{5.0};
};

/// A gated recurrent unit language model trained from scratch.
///
/// It is a real neural network — embedding, GRU cell, output softmax — trained
/// by backpropagation through time with Adam. Nothing here is a template or a
/// table of hand-written continuations: every probability it produces comes
/// from weights fitted to text.
///
///   h_t = (1 - z_t) * h_{t-1} + z_t * n_t
///   z_t = sigmoid(Wz x_t + Uz h_{t-1} + bz)
///   r_t = sigmoid(Wr x_t + Ur h_{t-1} + br)
///   n_t = tanh(Wh x_t + Uh (r_t * h_{t-1}) + bh)
///   logits = Wo h_t + bo
class NeuralLM {
public:
    NeuralLM() : NeuralLM(LmConfig{}, 1) {}
    explicit NeuralLM(LmConfig config, std::uint64_t seed = 1337);

    [[nodiscard]] const LmConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::size_t parameter_count() const noexcept { return params_.size(); }
    [[nodiscard]] std::uint64_t tokens_seen() const noexcept { return tokensSeen_; }
    [[nodiscard]] std::uint64_t steps() const noexcept { return adamSteps_; }

    /// One optimisation step over `inputs` -> `targets`. Returns the mean loss.
    double train_step(const std::vector<int>& inputs, const std::vector<int>& targets);

    /// Mean cross-entropy over the sequence without touching the weights.
    [[nodiscard]] double sequence_loss(const std::vector<int>& inputs,
                                       const std::vector<int>& targets) const;

    /// Runs the recurrence over `tokens` and returns the final hidden state.
    [[nodiscard]] std::vector<double> advance(const std::vector<int>& tokens) const;
    /// Hidden state after consuming `token` from `hidden`.
    [[nodiscard]] std::vector<double> advance_one(int token,
                                                   const std::vector<double>& hidden) const;
    /// Softmax distribution over the vocabulary for a hidden state.
    [[nodiscard]] std::vector<double> output_probs(const std::vector<double>& hidden) const;

    /// Compares the analytic gradient against finite differences on a tiny
    /// random batch. Returns the maximum relative error (should be < 1e-5).
    [[nodiscard]] double gradient_check(double eps = 1e-5) const;

    [[nodiscard]] std::string serialize() const;
    [[nodiscard]] static bool deserialize(const std::string& blob, NeuralLM& out);

private:
    struct Layout {
        std::size_t emb, Wz, Wr, Wh, Uz, Ur, Uh, bz, br, bh, Wo, bo, total;
    };

    [[nodiscard]] Layout compute_layout() const;

    struct Cache {
        std::vector<double> x;      // T * D
        std::vector<double> hPrev;  // T * H
        std::vector<double> h;      // T * H
        std::vector<double> z;      // T * H
        std::vector<double> r;      // T * H
        std::vector<double> n;      // T * H
        std::vector<double> rh;     // T * H
        std::vector<double> probs;  // T * V
    };

    void forward(const std::vector<int>& inputs, const std::vector<int>& targets, Cache& cache,
                 double& loss) const;
    void backward(const std::vector<int>& inputs, const std::vector<int>& targets,
                  const Cache& cache, std::vector<double>& grads) const;
    void adam_update(std::vector<double>& grads);

    LmConfig config_;
    Layout layout_;
    std::vector<double> params_;
    std::vector<double> m_;
    std::vector<double> v_;
    std::uint64_t adamSteps_{0};
    std::uint64_t tokensSeen_{0};

    // View helpers: raw pointers into params_.
    const double* p_emb() const { return params_.data() + layout_.emb; }
    const double* p_Wz() const { return params_.data() + layout_.Wz; }
    const double* p_Wr() const { return params_.data() + layout_.Wr; }
    const double* p_Wh() const { return params_.data() + layout_.Wh; }
    const double* p_Uz() const { return params_.data() + layout_.Uz; }
    const double* p_Ur() const { return params_.data() + layout_.Ur; }
    const double* p_Uh() const { return params_.data() + layout_.Uh; }
    const double* p_bz() const { return params_.data() + layout_.bz; }
    const double* p_br() const { return params_.data() + layout_.br; }
    const double* p_bh() const { return params_.data() + layout_.bh; }
    const double* p_Wo() const { return params_.data() + layout_.Wo; }
    const double* p_bo() const { return params_.data() + layout_.bo; }
};

}  // namespace nexus::lm
