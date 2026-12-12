#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <sndfile.h>

namespace fs = std::filesystem;

struct ResultadoLoop {
    std::string archivo;
    int sample_rate = 0;
    double frecuencia_hz = 0.0;
    long long start_point = 0;
    long long loop_start_point = 0;
    long long end_point = 0;
    double similitud_score = 0.0;
};

struct AudioData {
    std::vector<double> mono;
    int sample_rate = 0;
};

// Elimina tendencia lineal (equivalente a scipy.signal.detrend(x, type='linear'))
std::vector<double> detrend_linear(const std::vector<double>& x) {
    const size_t n = x.size();
    std::vector<double> out(n, 0.0);
    if (n < 2) {
        return out;
    }

    const double mean_t = 0.5 * static_cast<double>(n - 1);
    double sum_y = 0.0;
    for (double val : x) {
        sum_y += val;
    }
    const double mean_y = sum_y / static_cast<double>(n);

    double num = 0.0;
    double den = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double dt = static_cast<double>(i) - mean_t;
        const double dy = x[i] - mean_y;
        num += dt * dy;
        den += dt * dt;
    }

    const double slope = (den > 1e-18) ? (num / den) : 0.0;
    const double intercept = mean_y - slope * mean_t;

    for (size_t i = 0; i < n; ++i) {
        const double trend = slope * static_cast<double>(i) + intercept;
        out[i] = x[i] - trend;
    }
    return out;
}

std::optional<AudioData> leer_wav_mono(const std::string& ruta) {
    SF_INFO sfinfo{};
    SNDFILE* file = sf_open(ruta.c_str(), SFM_READ, &sfinfo);
    if (!file) {
        std::cerr << "Error al abrir " << fs::path(ruta).filename().string()
                  << ": " << sf_strerror(nullptr) << "\n";
        return std::nullopt;
    }

    if (sfinfo.channels <= 0 || sfinfo.frames <= 0 || sfinfo.samplerate <= 0) {
        sf_close(file);
        return std::nullopt;
    }

    const size_t total_frames = static_cast<size_t>(sfinfo.frames);
    const size_t channels = static_cast<size_t>(sfinfo.channels);

    std::vector<double> interleaved(total_frames * channels, 0.0);
    const sf_count_t read_frames = sf_readf_double(file, interleaved.data(), sfinfo.frames);
    sf_close(file);

    if (read_frames <= 0) {
        return std::nullopt;
    }

    const size_t valid_frames = static_cast<size_t>(read_frames);
    AudioData data;
    data.sample_rate = sfinfo.samplerate;
    data.mono.resize(valid_frames, 0.0);

    for (size_t i = 0; i < valid_frames; ++i) {
        double acc = 0.0;
        for (size_t c = 0; c < channels; ++c) {
            acc += interleaved[i * channels + c];
        }
        data.mono[i] = acc / static_cast<double>(channels);
    }

    return data;
}

std::optional<double> detectar_periodo_fundamental(
    const std::vector<double>& mono,
    int sr,
    double offset = 0.5,
    double f_min = 30.0,
    double f_max = 4000.0) {
    int check_len = static_cast<int>(sr * 0.5);
    int start_check = static_cast<int>(static_cast<double>(mono.size()) * offset);
    const int n_total = static_cast<int>(mono.size());

    if (n_total < start_check + check_len) {
        start_check = std::max(0, n_total - check_len);
        check_len = std::min(n_total, check_len);
    }

    if (check_len < 16 || start_check < 0) {
        return std::nullopt;
    }

    std::vector<double> slice(
        mono.begin() + start_check,
        mono.begin() + start_check + check_len);
    std::vector<double> segmento = detrend_linear(slice);

    double max_amp = 0.0;
    for (double v : segmento) {
        max_amp = std::max(max_amp, std::abs(v));
    }
    if (max_amp < 1e-7) {
        return std::nullopt;
    }

    // Autocorrelación para lags >= 0: corr[lag] = sum_{i=0}^{m-1-lag} s[i] * s[i+lag]
    const size_t m = segmento.size();
    std::vector<double> corr(m, 0.0);
    for (size_t lag = 0; lag < m; ++lag) {
        double sum = 0.0;
        for (size_t i = 0; i + lag < m; ++i) {
            sum += segmento[i] * segmento[i + lag];
        }
        corr[lag] = sum;
    }

    // Compensación por longitud solapada (d = m, m-1, ..., 1)
    double max_corr_abs = 0.0;
    for (size_t lag = 0; lag < m; ++lag) {
        const double d = static_cast<double>(m - lag);
        corr[lag] /= d;
        max_corr_abs = std::max(max_corr_abs, std::abs(corr[lag]));
    }

    if (max_corr_abs <= 1e-18) {
        return std::nullopt;
    }
    for (double& v : corr) {
        v /= max_corr_abs;
    }

    const int min_lag = std::max(2, static_cast<int>(sr / f_max));
    const int max_lag = std::min(static_cast<int>(m) - 2, static_cast<int>(sr / f_min));
    if (max_lag <= min_lag) {
        return std::nullopt;
    }

    int mejor_pico = -1;
    double mejor_valor = -std::numeric_limits<double>::infinity();

    for (int lag = min_lag + 1; lag < max_lag; ++lag) {
        if (corr[lag] > corr[lag - 1] && corr[lag] >= corr[lag + 1]) {
            if (corr[lag] > mejor_valor) {
                mejor_valor = corr[lag];
                mejor_pico = lag;
            }
        }
    }

    if (mejor_pico <= 0) {
        return std::nullopt;
    }

    // Refinamiento parabólico seguro
    if (mejor_pico > 0 && mejor_pico + 1 < static_cast<int>(m)) {
        const double y1 = corr[mejor_pico - 1];
        const double y2 = corr[mejor_pico];
        const double y3 = corr[mejor_pico + 1];
        const double denom = y1 - 2.0 * y2 + y3;
        if (std::abs(denom) > 1e-12) {
            const double delta = 0.5 * (y1 - y3) / denom;
            if (delta >= -1.0 && delta <= 1.0) {
                return static_cast<double>(mejor_pico) + delta;
            }
        }
    }

    return static_cast<double>(mejor_pico);
}

std::vector<size_t> encontrar_cruces_por_cero(const std::vector<double>& signal) {
    std::vector<size_t> cruces;
    if (signal.size() < 2) {
        return cruces;
    }
    cruces.reserve(signal.size() / 8);
    for (size_t i = 0; i + 1 < signal.size(); ++i) {
        if (signal[i] <= 0.0 && signal[i + 1] > 0.0) {
            cruces.push_back(i + 1);
        }
    }
    return cruces;
}

double norma_euclidiana(const std::vector<double>& v) {
    double acc = 0.0;
    for (double val : v) {
        acc += val * val;
    }
    return std::sqrt(acc);
}

double producto_punto(const std::vector<double>& a, const std::vector<double>& b) {
    const size_t n = std::min(a.size(), b.size());
    double acc = 0.0;
    for (size_t i = 0; i < n; ++i) {
        acc += a[i] * b[i];
    }
    return acc;
}

std::optional<ResultadoLoop> buscar_loop_teclado(
    const std::string& archivo_entrada,
    double inicio_busqueda_perc = 0.35,
    double fin_busqueda_perc = 0.90,
    double duracion_min_loop_seg = 0.5,
    size_t paso_candidatos = 1) {
    auto audio_opt = leer_wav_mono(archivo_entrada);
    if (!audio_opt.has_value()) {
        return std::nullopt;
    }

    const auto& mono = audio_opt->mono;
    const int sr = audio_opt->sample_rate;
    const size_t total_samples = mono.size();

    if (total_samples < static_cast<size_t>(sr)) {
        return std::nullopt;
    }

    auto periodo_opt = detectar_periodo_fundamental(mono, sr);
    if (!periodo_opt.has_value() || *periodo_opt < 2.0) {
        return std::nullopt;
    }
    const double periodo_t0 = *periodo_opt;

    const std::vector<size_t> cruces_positivos = encontrar_cruces_por_cero(mono);
    const size_t limite_s = static_cast<size_t>(static_cast<double>(total_samples) * inicio_busqueda_perc);
    const size_t limite_e = static_cast<size_t>(static_cast<double>(total_samples) * fin_busqueda_perc);

    std::vector<size_t> cruces_validos;
    cruces_validos.reserve(cruces_positivos.size());
    for (size_t c : cruces_positivos) {
        if (c >= limite_s && c <= limite_e) {
            cruces_validos.push_back(c);
        }
    }

    if (cruces_validos.size() < 2 || cruces_positivos.empty()) {
        return std::nullopt;
    }

    bool encontrado = false;
    size_t mejor_start = 0;
    size_t mejor_end = 0;
    double max_score = -std::numeric_limits<double>::infinity();

    const size_t ventana_comparacion = std::max<size_t>(8, static_cast<size_t>(std::llround(periodo_t0 * 3.0)));
    const double min_loop_samples = static_cast<double>(sr) * duracion_min_loop_seg;
    const size_t step = std::max<size_t>(1, paso_candidatos);

    for (size_t idx_s = 0; idx_s < cruces_validos.size(); idx_s += step) {
        const size_t s_cand = cruces_validos[idx_s];
        if (s_cand + ventana_comparacion >= total_samples) {
            break;
        }

        std::vector<double> slice_s(mono.begin() + s_cand, mono.begin() + s_cand + ventana_comparacion);
        std::vector<double> seg_s = detrend_linear(slice_s);
        const double norm_s = norma_euclidiana(seg_s);
        if (norm_s < 1e-8) {
            continue;
        }

        if (limite_e <= s_cand) {
            continue;
        }
        const int max_multiplo = static_cast<int>((limite_e - s_cand) / periodo_t0) + 1;

        for (int multiplo = 1; multiplo < std::max(2, max_multiplo); ++multiplo) {
            const double longitud_ideal = static_cast<double>(multiplo) * periodo_t0;
            if (longitud_ideal < min_loop_samples) {
                continue;
            }

            const double e_ideal = static_cast<double>(s_cand) + longitud_ideal;
            if (e_ideal > static_cast<double>(limite_e)) {
                break;
            }

            // Búsqueda binaria del cruce por cero más cercano a e_ideal
            auto it = std::lower_bound(
                cruces_positivos.begin(),
                cruces_positivos.end(),
                static_cast<size_t>(std::llround(e_ideal)));

            size_t e_exacto = 0;
            if (it == cruces_positivos.end()) {
                e_exacto = cruces_positivos.back();
            } else if (it == cruces_positivos.begin()) {
                e_exacto = *it;
            } else {
                const size_t mayor = *it;
                const size_t menor = *(it - 1);
                const double dist_mayor = std::abs(static_cast<double>(mayor) - e_ideal);
                const double dist_menor = std::abs(static_cast<double>(menor) - e_ideal);
                e_exacto = (dist_menor <= dist_mayor) ? menor : mayor;
            }

            if (e_exacto <= s_cand ||
                std::abs(static_cast<double>(e_exacto) - e_ideal) > periodo_t0 * 0.12) {
                continue;
            }

            if (e_exacto + ventana_comparacion >= total_samples) {
                continue;
            }

            std::vector<double> slice_e(mono.begin() + e_exacto, mono.begin() + e_exacto + ventana_comparacion);
            std::vector<double> seg_e = detrend_linear(slice_e);
            const double norm_e = norma_euclidiana(seg_e);
            if (norm_e < 1e-8) {
                continue;
            }

            const double similitud = producto_punto(seg_s, seg_e) / (norm_s * norm_e);
            const double factor_longitud =
                1.0 + 0.1 * (static_cast<double>(e_exacto - s_cand) / static_cast<double>(std::max<size_t>(1, total_samples)));
            const double score = similitud * factor_longitud;

            if (score > max_score) {
                max_score = score;
                mejor_start = s_cand;
                mejor_end = e_exacto;
                encontrado = true;
            }
        }
    }

    if (!encontrado) {
        return std::nullopt;
    }

    ResultadoLoop res;
    res.archivo = fs::path(archivo_entrada).filename().string();
    res.sample_rate = sr;
    res.frecuencia_hz = std::round((static_cast<double>(sr) / periodo_t0) * 100.0) / 100.0;
    res.start_point = 0;
    res.loop_start_point = static_cast<long long>(mejor_start);
    res.end_point = static_cast<long long>(mejor_end);
    res.similitud_score = std::round(max_score * 10000.0) / 10000.0;
    return res;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cout << "Uso: " << argv[0] << " <archivo1.wav> [archivo2.wav ...]\n";
        std::cout << "Tip: En consola puedes arrastrar uno o varios archivos .wav como argumentos.\n";
        return 1;
    }

    std::cout << "\n======================================================\n";
    std::cout << "   VALORES EXACTOS PARA LA PANTALLA DE TU TECLADO\n";
    std::cout << "======================================================\n";

    for (int i = 1; i < argc; ++i) {
        const std::string ruta = argv[i];
        auto res_opt = buscar_loop_teclado(ruta);
        if (res_opt.has_value()) {
            const auto& res = *res_opt;
            std::cout << "ARCHIVO          : " << res.archivo << " (" << res.frecuencia_hz << " Hz)\n";
            std::cout << "START POINT      : " << res.start_point << "\n";
            std::cout << "LOOP START POINT : " << res.loop_start_point << "\n";
            std::cout << "END POINT        : " << res.end_point << "\n";
            std::cout << "SCORE            : " << res.similitud_score << "\n";
            std::cout << "------------------------------------------------------\n";
        } else {
            std::cout << "ARCHIVO          : " << fs::path(ruta).filename().string() << "\n";
            std::cout << "No se encontro un punto de bucle valido.\n";
            std::cout << "------------------------------------------------------\n";
        }
    }

    return 0;
}