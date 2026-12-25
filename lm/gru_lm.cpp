#include "lm/gru_lm.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>

namespace nexus::lm {
namespace {

double sigmoid(double x) {
    if (x >= 0.0) {
        const double e = std::exp(-x);
        return 1.0 / (1.0 + e);
    }
    const double e = std::exp(x);
    return e / (1.0 + e);
}

/// out[i] = sum_j W[i*cols + j] * x[j]
void matvec(double* out, const double* W, const double* x, int rows, int cols) {
    for (int i = 0; i < rows; ++i) {
        const double* row = W + static_cast<std::size_t>(i) * cols;
        double sum = 0.0;
        for (int j = 0; j < cols; ++j) sum += row[j] * x[j];
        out[i] = sum;
    }
}

/// out[i] += sum_j W[i*cols + j] * x[j]  (matvec, accumulated)
void matvec_add(double* out, const double* W, const double* x, int rows, int cols) {
    for (int i = 0; i < rows; ++i) {
        const double* row = W + static_cast<std::size_t>(i) * cols;
        double sum = 0.0;
        for (int j = 0; j < cols; ++j) sum += row[j] * x[j];
        out[i] += sum;
    }
}

/// dz[j] += sum_i W[i*cols + j] * dy[i]  (transpose matvec, accumulated)
void matvec_t_add(double* dz, const double* W, const double* dy, int rows, int cols) {
    for (int i = 0; i < rows; ++i) {
        const double g = dy[i];
        if (g == 0.0) continue;
        const double* row = W + static_cast<std::size_t>(i) * cols;
        for (int j = 0; j < cols; ++j) dz[j] += row[j] * g;
    }
}

/// dW[i*cols + j] += dy[i] * x[j]
void outer_add(double* dW, const double* dy, const double* x, int rows, int cols) {
    for (int i = 0; i < rows; ++i) {
        const double g = dy[i];
        if (g == 0.0) continue;
        double* row = dW + static_cast<std::size_t>(i) * cols;
        for (int j = 0; j < cols; ++j) row[j] += g * x[j];
    }
}

}  // namespace

NeuralLM::NeuralLM(LmConfig config, std::uint64_t seed) : config_(config) {
    if (config_.vocab < 4) config_.vocab = 4;
    if (config_.dim < 2) config_.dim = 2;
    if (config_.hidden < 2) config_.hidden = 2;
    layout_ = compute_layout();
    params_.assign(layout_.total, 0.0);
    m_.assign(layout_.total, 0.0);
    v_.assign(layout_.total, 0.0);

    std::mt19937_64 rng(seed);
    const auto uniform = [&](double scale) {
        std::uniform_real_distribution<double> d(-scale, scale);
        return d(rng);
    };
    const double s_z = 1.0 / std::sqrt(static_cast<double>(config_.dim));
    const double s_u = 1.0 / std::sqrt(static_cast<double>(config_.hidden));
    const double s_o = 1.0 / std::sqrt(static_cast<double>(config_.hidden));

    for (int i = 0; i < config_.vocab; ++i)
        for (int j = 0; j < config_.dim; ++j)
            params_[layout_.emb + static_cast<std::size_t>(i) * config_.dim + j] = uniform(0.1);

    const std::size_t d = static_cast<std::size_t>(config_.dim);
    const std::size_t h = static_cast<std::size_t>(config_.hidden);
    const int H = config_.hidden;
    const int D = config_.dim;
    const int V = config_.vocab;

    auto fill = [&](std::size_t offset, int rows, int cols, double scale) {
        for (int i = 0; i < rows; ++i)
            for (int j = 0; j < cols; ++j)
                params_[offset + static_cast<std::size_t>(i) * cols + j] = uniform(scale);
    };
    fill(layout_.Wz, H, D, s_z);
    fill(layout_.Wr, H, D, s_z);
    fill(layout_.Wh, H, D, s_z);
    fill(layout_.Uz, H, H, s_u);
    fill(layout_.Ur, H, H, s_u);
    fill(layout_.Uh, H, H, s_u);
    fill(layout_.Wo, V, H, s_o);
    (void)d;
    (void)h;

    // Forget-gate bias: a mildly positive value keeps memory alive early in
    // training instead of collapsing to a zero state.
    for (int i = 0; i < H; ++i) params_[layout_.bz + static_cast<std::size_t>(i)] = 1.0;
}

NeuralLM::Layout NeuralLM::compute_layout() const {
    Layout l{};
    const std::size_t V = static_cast<std::size_t>(config_.vocab);
    const std::size_t D = static_cast<std::size_t>(config_.dim);
    const std::size_t H = static_cast<std::size_t>(config_.hidden);
    std::size_t off = 0;
    l.emb = off; off += V * D;
    l.Wz = off;  off += H * D;
    l.Wr = off;  off += H * D;
    l.Wh = off;  off += H * D;
    l.Uz = off;  off += H * H;
    l.Ur = off;  off += H * H;
    l.Uh = off;  off += H * H;
    l.bz = off;  off += H;
    l.br = off;  off += H;
    l.bh = off;  off += H;
    l.Wo = off;  off += V * H;
    l.bo = off;  off += V;
    l.total = off;
    return l;
}

void NeuralLM::forward(const std::vector<int>& inputs, const std::vector<int>& targets,
                       Cache& cache, double& loss) const {
    const int V = config_.vocab;
    const int D = config_.dim;
    const int H = config_.hidden;
    const std::size_t T = inputs.size();

    cache.x.assign(T * static_cast<std::size_t>(D), 0.0);
    cache.hPrev.assign(T * static_cast<std::size_t>(H), 0.0);
    cache.h.assign(T * static_cast<std::size_t>(H), 0.0);
    cache.z.assign(T * static_cast<std::size_t>(H), 0.0);
    cache.r.assign(T * static_cast<std::size_t>(H), 0.0);
    cache.n.assign(T * static_cast<std::size_t>(H), 0.0);
    cache.rh.assign(T * static_cast<std::size_t>(H), 0.0);
    cache.probs.assign(T * static_cast<std::size_t>(V), 0.0);

    const double* emb = p_emb();
    const double* Wz = p_Wz();
    const double* Wr = p_Wr();
    const double* Wh = p_Wh();
    const double* Uz = p_Uz();
    const double* Ur = p_Ur();
    const double* Uh = p_Uh();
    const double* bz = p_bz();
    const double* br = p_br();
    const double* bh = p_bh();
    const double* Wo = p_Wo();
    const double* bo = p_bo();

    std::vector<double> hPrev(static_cast<std::size_t>(H), 0.0);
    std::vector<double> hCur(static_cast<std::size_t>(H), 0.0);
    std::vector<double> preZ(static_cast<std::size_t>(H), 0.0);
    std::vector<double> preR(static_cast<std::size_t>(H), 0.0);
    std::vector<double> preN(static_cast<std::size_t>(H), 0.0);
    std::vector<double> rhPrev(static_cast<std::size_t>(H), 0.0);
    std::vector<double> logits(static_cast<std::size_t>(V), 0.0);

    loss = 0.0;
    for (std::size_t t = 0; t < T; ++t) {
        const int token = inputs[t];
        const double* x = emb + static_cast<std::size_t>(token < 0 ? 0 : token % V) * D;

        std::memcpy(cache.x.data() + t * D, x, static_cast<std::size_t>(D) * sizeof(double));
        std::memcpy(cache.hPrev.data() + t * H, hPrev.data(), static_cast<std::size_t>(H) * sizeof(double));

        matvec(preZ.data(), Wz, x, H, D);
        matvec_add(preZ.data(), Uz, hPrev.data(), H, H);
        for (int i = 0; i < H; ++i) preZ[i] += bz[i];

        matvec(preR.data(), Wr, x, H, D);
        matvec_add(preR.data(), Ur, hPrev.data(), H, H);
        for (int i = 0; i < H; ++i) preR[i] += br[i];

        for (int i = 0; i < H; ++i) {
            cache.z[t * H + static_cast<std::size_t>(i)] = sigmoid(preZ[i]);
            cache.r[t * H + static_cast<std::size_t>(i)] = sigmoid(preR[i]);
            rhPrev[static_cast<std::size_t>(i)] =
                cache.r[t * H + static_cast<std::size_t>(i)] * hPrev[static_cast<std::size_t>(i)];
            cache.rh[t * H + static_cast<std::size_t>(i)] = rhPrev[static_cast<std::size_t>(i)];
        }

        matvec(preN.data(), Wh, x, H, D);
        matvec_add(preN.data(), Uh, rhPrev.data(), H, H);
        for (int i = 0; i < H; ++i) preN[i] += bh[i];
        for (int i = 0; i < H; ++i) {
            const double nn = std::tanh(preN[i]);
            cache.n[t * H + static_cast<std::size_t>(i)] = nn;
            const double zz = cache.z[t * H + static_cast<std::size_t>(i)];
            hCur[static_cast<std::size_t>(i)] =
                (1.0 - zz) * hPrev[static_cast<std::size_t>(i)] + zz * nn;
            cache.h[t * H + static_cast<std::size_t>(i)] = hCur[static_cast<std::size_t>(i)];
        }

        matvec(logits.data(), Wo, hCur.data(), V, H);
        for (int v = 0; v < V; ++v) logits[static_cast<std::size_t>(v)] += bo[v];

        double maxLogit = logits[0];
        for (int v = 1; v < V; ++v) maxLogit = std::max(maxLogit, logits[static_cast<std::size_t>(v)]);
        double sum = 0.0;
        for (int v = 0; v < V; ++v) {
            logits[static_cast<std::size_t>(v)] = std::exp(logits[static_cast<std::size_t>(v)] - maxLogit);
            sum += logits[static_cast<std::size_t>(v)];
        }
        for (int v = 0; v < V; ++v)
            cache.probs[t * V + static_cast<std::size_t>(v)] = logits[static_cast<std::size_t>(v)] / sum;

        if (t < targets.size()) {
            const int target = targets[t] < 0 ? 0 : targets[t] % V;
            const double p = std::max(cache.probs[t * V + static_cast<std::size_t>(target)], 1e-12);
            loss += -std::log(p);
        }

        hPrev.swap(hCur);
    }

    if (T > 0) loss /= static_cast<double>(T);
}

void NeuralLM::backward(const std::vector<int>& inputs, const std::vector<int>& targets,
                        const Cache& cache, std::vector<double>& grads) const {
    const int V = config_.vocab;
    const int D = config_.dim;
    const int H = config_.hidden;
    const std::size_t T = inputs.size();

    const double* Wz = p_Wz();
    const double* Wr = p_Wr();
    const double* Wh = p_Wh();
    const double* Uz = p_Uz();
    const double* Ur = p_Ur();
    const double* Uh = p_Uh();
    const double* Wo = p_Wo();

    const double scale = T > 0 ? 1.0 / static_cast<double>(T) : 1.0;

    double* dEmb = grads.data() + layout_.emb;
    double* dWz = grads.data() + layout_.Wz;
    double* dWr = grads.data() + layout_.Wr;
    double* dWh = grads.data() + layout_.Wh;
    double* dUz = grads.data() + layout_.Uz;
    double* dUr = grads.data() + layout_.Ur;
    double* dUh = grads.data() + layout_.Uh;
    double* dbz = grads.data() + layout_.bz;
    double* dbr = grads.data() + layout_.br;
    double* dbh = grads.data() + layout_.bh;
    double* dWo = grads.data() + layout_.Wo;
    double* dbo = grads.data() + layout_.bo;

    std::vector<double> dhNext(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dh(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dhPrev(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dz(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dn(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dpn(static_cast<std::size_t>(H), 0.0);
    std::vector<double> drh(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dr(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dpz(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dpr(static_cast<std::size_t>(H), 0.0);
    std::vector<double> dlogits(static_cast<std::size_t>(V), 0.0);

    for (std::size_t rev = T; rev > 0; --rev) {
        const std::size_t t = rev - 1;
        const int target = t < targets.size() ? (targets[t] < 0 ? 0 : targets[t] % V) : 0;

        for (int v = 0; v < V; ++v)
            dlogits[static_cast<std::size_t>(v)] =
                cache.probs[t * V + static_cast<std::size_t>(v)] * scale;
        dlogits[static_cast<std::size_t>(target)] -= scale;

        const double* h = cache.h.data() + t * H;
        const double* hPrev = cache.hPrev.data() + t * H;
        const double* x = cache.x.data() + t * D;
        const double* z = cache.z.data() + t * H;
        const double* r = cache.r.data() + t * H;
        const double* n = cache.n.data() + t * H;
        const double* rh = cache.rh.data() + t * H;

        outer_add(dWo, dlogits.data(), h, V, H);
        for (int v = 0; v < V; ++v) dbo[v] += dlogits[static_cast<std::size_t>(v)];

        std::fill(dh.begin(), dh.end(), 0.0);
        matvec_t_add(dh.data(), Wo, dlogits.data(), V, H);
        for (int i = 0; i < H; ++i) dh[static_cast<std::size_t>(i)] += dhNext[static_cast<std::size_t>(i)];

        for (int i = 0; i < H; ++i) {
            const std::size_t ii = static_cast<std::size_t>(i);
            dz[ii] = dh[ii] * (n[ii] - hPrev[ii]);
            dn[ii] = dh[ii] * z[ii];
            dhPrev[ii] = dh[ii] * (1.0 - z[ii]);
        }

        for (int i = 0; i < H; ++i) {
            const std::size_t ii = static_cast<std::size_t>(i);
            dpn[ii] = dn[ii] * (1.0 - n[ii] * n[ii]);
            dbh[i] += dpn[ii];
        }
        outer_add(dWh, dpn.data(), x, H, D);
        outer_add(dUh, dpn.data(), rh, H, H);

        std::fill(drh.begin(), drh.end(), 0.0);
        matvec_t_add(drh.data(), Uh, dpn.data(), H, H);
        for (int i = 0; i < H; ++i) {
            const std::size_t ii = static_cast<std::size_t>(i);
            dr[ii] = drh[ii] * hPrev[ii];
            dhPrev[ii] += drh[ii] * r[ii];
        }

        for (int i = 0; i < H; ++i) {
            const std::size_t ii = static_cast<std::size_t>(i);
            dpz[ii] = dz[ii] * z[ii] * (1.0 - z[ii]);
            dbz[i] += dpz[ii];
        }
        outer_add(dWz, dpz.data(), x, H, D);
        outer_add(dUz, dpz.data(), hPrev, H, H);
        matvec_t_add(dhPrev.data(), Uz, dpz.data(), H, H);

        for (int i = 0; i < H; ++i) {
            const std::size_t ii = static_cast<std::size_t>(i);
            dpr[ii] = dr[ii] * r[ii] * (1.0 - r[ii]);
            dbr[i] += dpr[ii];
        }
        outer_add(dWr, dpr.data(), x, H, D);
        outer_add(dUr, dpr.data(), hPrev, H, H);
        matvec_t_add(dhPrev.data(), Ur, dpr.data(), H, H);

        // Embedding gradient for the input token of this step.
        const int token = inputs[t] < 0 ? 0 : inputs[t] % V;
        double* embRow = dEmb + static_cast<std::size_t>(token) * D;
        matvec_t_add(embRow, Wh, dpn.data(), H, D);
        matvec_t_add(embRow, Wz, dpz.data(), H, D);
        matvec_t_add(embRow, Wr, dpr.data(), H, D);

        dhNext.swap(dhPrev);
    }
}

double NeuralLM::train_step(const std::vector<int>& inputs, const std::vector<int>& targets) {
    if (inputs.empty() || inputs.size() != targets.size()) return 0.0;

    Cache cache;
    double loss = 0.0;
    forward(inputs, targets, cache, loss);

    std::vector<double> grads(layout_.total, 0.0);
    backward(inputs, targets, cache, grads);

    // Global norm clipping keeps a bad batch from blowing the weights up.
    double norm = 0.0;
    for (double g : grads) norm += g * g;
    norm = std::sqrt(norm);
    if (norm > config_.clipNorm && norm > 0.0) {
        const double factor = config_.clipNorm / norm;
        for (double& g : grads) g *= factor;
    }

    adam_update(grads);
    tokensSeen_ += inputs.size();
    return loss;
}

void NeuralLM::adam_update(std::vector<double>& grads) {
    ++adamSteps_;
    const double b1 = config_.beta1;
    const double b2 = config_.beta2;
    const double eps = config_.epsilon;
    const double lr = config_.learningRate;
    const double bc1 = 1.0 - std::pow(b1, static_cast<double>(adamSteps_));
    const double bc2 = 1.0 - std::pow(b2, static_cast<double>(adamSteps_));

    for (std::size_t i = 0; i < params_.size(); ++i) {
        const double g = grads[i];
        m_[i] = b1 * m_[i] + (1.0 - b1) * g;
        v_[i] = b2 * v_[i] + (1.0 - b2) * g * g;
        const double mHat = m_[i] / bc1;
        const double vHat = v_[i] / bc2;
        params_[i] -= lr * mHat / (std::sqrt(vHat) + eps);
    }
}

double NeuralLM::sequence_loss(const std::vector<int>& inputs,
                               const std::vector<int>& targets) const {
    if (inputs.empty() || inputs.size() != targets.size()) return 0.0;
    Cache cache;
    double loss = 0.0;
    forward(inputs, targets, cache, loss);
    return loss;
}

std::vector<double> NeuralLM::advance(const std::vector<int>& tokens) const {
    std::vector<double> h(static_cast<std::size_t>(config_.hidden), 0.0);
    for (int t : tokens) h = advance_one(t, h);
    return h;
}

std::vector<double> NeuralLM::advance_one(int token, const std::vector<double>& hidden) const {
    const int D = config_.dim;
    const int H = config_.hidden;
    const int V = config_.vocab;

    std::vector<double> hPrev = hidden;
    if (static_cast<int>(hPrev.size()) != H) hPrev.assign(static_cast<std::size_t>(H), 0.0);

    const double* x = p_emb() + static_cast<std::size_t>(token < 0 ? 0 : token % V) * D;
    std::vector<double> preZ(static_cast<std::size_t>(H), 0.0);
    std::vector<double> preR(static_cast<std::size_t>(H), 0.0);
    std::vector<double> preN(static_cast<std::size_t>(H), 0.0);
    std::vector<double> rh(static_cast<std::size_t>(H), 0.0);
    std::vector<double> z(static_cast<std::size_t>(H), 0.0);
    std::vector<double> r(static_cast<std::size_t>(H), 0.0);

    matvec(preZ.data(), p_Wz(), x, H, D);
    matvec_add(preZ.data(), p_Uz(), hPrev.data(), H, H);
    matvec(preR.data(), p_Wr(), x, H, D);
    matvec_add(preR.data(), p_Ur(), hPrev.data(), H, H);

    for (int i = 0; i < H; ++i) {
        z[static_cast<std::size_t>(i)] = sigmoid(preZ[i] + p_bz()[i]);
        r[static_cast<std::size_t>(i)] = sigmoid(preR[i] + p_br()[i]);
        rh[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] * hPrev[static_cast<std::size_t>(i)];
    }

    matvec(preN.data(), p_Wh(), x, H, D);
    matvec_add(preN.data(), p_Uh(), rh.data(), H, H);

    std::vector<double> hCur(static_cast<std::size_t>(H), 0.0);
    for (int i = 0; i < H; ++i) {
        const double nn = std::tanh(preN[i] + p_bh()[i]);
        hCur[static_cast<std::size_t>(i)] =
            (1.0 - z[static_cast<std::size_t>(i)]) * hPrev[static_cast<std::size_t>(i)] +
            z[static_cast<std::size_t>(i)] * nn;
    }
    return hCur;
}

std::vector<double> NeuralLM::output_probs(const std::vector<double>& hidden) const {
    const int V = config_.vocab;
    const int H = config_.hidden;
    std::vector<double> h = hidden;
    if (static_cast<int>(h.size()) != H) h.assign(static_cast<std::size_t>(H), 0.0);

    std::vector<double> logits(static_cast<std::size_t>(V), 0.0);
    matvec(logits.data(), p_Wo(), h.data(), V, H);
    for (int v = 0; v < V; ++v) logits[static_cast<std::size_t>(v)] += p_bo()[v];

    double maxLogit = logits[0];
    for (int v = 1; v < V; ++v) maxLogit = std::max(maxLogit, logits[static_cast<std::size_t>(v)]);
    double sum = 0.0;
    for (int v = 0; v < V; ++v) {
        logits[static_cast<std::size_t>(v)] = std::exp(logits[static_cast<std::size_t>(v)] - maxLogit);
        sum += logits[static_cast<std::size_t>(v)];
    }
    for (int v = 0; v < V; ++v) logits[static_cast<std::size_t>(v)] /= sum;
    return logits;
}

double NeuralLM::gradient_check(double eps) const {
    // Tiny model so every parameter can be checked exhaustively.
    LmConfig cfg;
    cfg.vocab = 6;
    cfg.dim = 3;
    cfg.hidden = 4;
    cfg.learningRate = 0.0;
    NeuralLM probe(cfg, 20240101);

    const std::vector<int> inputs = {0, 3, 4, 1, 5, 2};
    const std::vector<int> targets = {3, 4, 1, 5, 2, 1};

    Cache cache;
    double loss = 0.0;
    probe.forward(inputs, targets, cache, loss);

    std::vector<double> analytic(probe.params_.size(), 0.0);
    probe.backward(inputs, targets, cache, analytic);

    double maxRel = 0.0;
    std::vector<double> saved = probe.params_;
    for (std::size_t i = 0; i < probe.params_.size(); ++i) {
        probe.params_ = saved;
        probe.params_[i] = saved[i] + eps;
        double lossPlus = 0.0;
        Cache c1;
        probe.forward(inputs, targets, c1, lossPlus);

        probe.params_[i] = saved[i] - eps;
        double lossMinus = 0.0;
        Cache c2;
        probe.forward(inputs, targets, c2, lossMinus);

        const double numeric = (lossPlus - lossMinus) / (2.0 * eps);
        const double diff = std::abs(numeric - analytic[i]);
        const double denom = std::max(1e-8, std::abs(numeric) + std::abs(analytic[i]));
        maxRel = std::max(maxRel, diff / denom);
    }
    probe.params_ = saved;
    return maxRel;
}

std::string NeuralLM::serialize() const {
    std::string out;
    out.reserve(params_.size() * sizeof(double) + 64);
    const char magic[8] = {'N', 'X', 'L', 'M', '0', '0', '0', '1'};
    out.append(magic, 8);

    auto put_int = [&](int v) { out.append(reinterpret_cast<const char*>(&v), sizeof(v)); };
    auto put_u64 = [&](std::uint64_t v) { out.append(reinterpret_cast<const char*>(&v), sizeof(v)); };
    auto put_double = [&](double v) { out.append(reinterpret_cast<const char*>(&v), sizeof(v)); };

    put_int(config_.vocab);
    put_int(config_.dim);
    put_int(config_.hidden);
    put_double(config_.learningRate);
    put_u64(adamSteps_);
    put_u64(tokensSeen_);
    const std::uint64_t count = params_.size();
    put_u64(count);
    out.append(reinterpret_cast<const char*>(params_.data()),
               params_.size() * sizeof(double));
    out.append(reinterpret_cast<const char*>(m_.data()), m_.size() * sizeof(double));
    out.append(reinterpret_cast<const char*>(v_.data()), v_.size() * sizeof(double));
    return out;
}

bool NeuralLM::deserialize(const std::string& blob, NeuralLM& out) {
    if (blob.size() < 8 + 16) return false;
    const char magic[8] = {'N', 'X', 'L', 'M', '0', '0', '0', '1'};
    if (std::memcmp(blob.data(), magic, 8) != 0) return false;

    std::size_t pos = 8;
    auto get_int = [&](int& v) -> bool {
        if (pos + sizeof(int) > blob.size()) return false;
        std::memcpy(&v, blob.data() + pos, sizeof(int));
        pos += sizeof(int);
        return true;
    };
    auto get_u64 = [&](std::uint64_t& v) -> bool {
        if (pos + sizeof(std::uint64_t) > blob.size()) return false;
        std::memcpy(&v, blob.data() + pos, sizeof(std::uint64_t));
        pos += sizeof(std::uint64_t);
        return true;
    };
    auto get_double = [&](double& v) -> bool {
        if (pos + sizeof(double) > blob.size()) return false;
        std::memcpy(&v, blob.data() + pos, sizeof(double));
        pos += sizeof(double);
        return true;
    };

    LmConfig cfg;
    if (!get_int(cfg.vocab) || !get_int(cfg.dim) || !get_int(cfg.hidden)) return false;
    if (!get_double(cfg.learningRate)) return false;
    std::uint64_t steps = 0, seen = 0, count = 0;
    if (!get_u64(steps) || !get_u64(seen) || !get_u64(count)) return false;
    if (cfg.vocab < 2 || cfg.dim < 1 || cfg.hidden < 1) return false;

    NeuralLM model(cfg, 1);
    if (count != model.params_.size()) return false;
    const std::size_t bytes = static_cast<std::size_t>(count) * sizeof(double);
    if (pos + 3 * bytes > blob.size()) return false;
    std::memcpy(model.params_.data(), blob.data() + pos, bytes);
    pos += bytes;
    std::memcpy(model.m_.data(), blob.data() + pos, bytes);
    pos += bytes;
    std::memcpy(model.v_.data(), blob.data() + pos, bytes);

    model.adamSteps_ = steps;
    model.tokensSeen_ = seen;
    out = std::move(model);
    return true;
}

}  // namespace nexus::lm
