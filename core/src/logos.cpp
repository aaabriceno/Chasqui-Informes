#include "informes/logos.hpp"

#include "informes/compiler.hpp"
#include "informes/process.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace informes {

namespace {

// Minúsculas y sin tildes (UTF-8), para que "catolica" encuentre "Católica".
std::string normalizar(std::string_view s) {
    static const std::pair<const char*, char> kTildes[] = {
        {"á", 'a'}, {"é", 'e'}, {"í", 'i'}, {"ó", 'o'}, {"ú", 'u'}, {"ñ", 'n'},
        {"Á", 'a'}, {"É", 'e'}, {"Í", 'i'}, {"Ó", 'o'}, {"Ú", 'u'}, {"Ñ", 'n'},
    };
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        bool tilde = false;
        for (const auto& [con, sin] : kTildes) {
            if (s.substr(i, std::strlen(con)) == con) {
                out += sin;
                i += std::strlen(con) - 1;
                tilde = true;
                break;
            }
        }
        if (!tilde) out += static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    }
    return out;
}

// La extensión sale del contenido, no de la URL: una página de error no pasa por imagen.
std::string extension_de_imagen(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    char c[4] = {};
    in.read(c, 4);
    if (std::memcmp(c, "\x89PNG", 4) == 0) return ".png";
    if (std::memcmp(c, "\xFF\xD8\xFF", 3) == 0) return ".jpg";
    return "";
}

} // namespace

const std::vector<Universidad>& catalogo_universidades() {
    static const std::vector<Universidad> kUniversidades = {
        {"UNSA", "Universidad Nacional de San Agustín", "Arequipa",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/f/f9/Escudo_UNSA.png/500px-Escudo_UNSA.png"},
        {"UCSP", "Universidad Católica San Pablo", "Arequipa",
         "https://ucsp.edu.pe/wp-content/themes/ucsp/assets/favicon/apple-touch-icon.png"},
        {"UNI", "Universidad Nacional de Ingeniería", "Lima",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/f/f7/Uni-logo_transparente_granate.png/500px-Uni-logo_transparente_granate.png"},
        {"UNMSM", "Universidad Nacional Mayor de San Marcos", "Lima",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/3/3a/UNMSM_coatofarms_seal.svg/500px-UNMSM_coatofarms_seal.svg.png"},
        {"PUCP", "Pontificia Universidad Católica del Perú", "Lima",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/2/2b/PUCP_text_logo.svg/500px-PUCP_text_logo.svg.png"},
        {"UTEC", "Universidad de Ingeniería y Tecnología", "Lima",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/a/a1/UTEC-Logo.jpg/500px-UTEC-Logo.jpg"},
        {"UPC", "Universidad Peruana de Ciencias Aplicadas", "Lima",
         "https://upload.wikimedia.org/wikipedia/commons/f/fc/UPC_logo_transparente.png"},
        {"ULIMA", "Universidad de Lima", "Lima",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/e/e2/Universidad_de_Lima_logo.svg/500px-Universidad_de_Lima_logo.svg.png"},
        {"USIL", "Universidad San Ignacio de Loyola", "Lima",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/5/53/Usil.jpg/500px-Usil.jpg"},
        {"UTP", "Universidad Tecnológica del Perú", "Lima",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/5/50/Utplogonuevo.svg/500px-Utplogonuevo.svg.png"},
        {"UNFV", "Universidad Nacional Federico Villarreal", "Lima",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/4/4f/Escudo_UNFV.png/500px-Escudo_UNFV.png"},
        {"UCV", "Universidad César Vallejo", "Trujillo",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/4/46/LogoUCV_2018.png/500px-LogoUCV_2018.png"},
        {"UNT", "Universidad Nacional de Trujillo", "Trujillo",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/2/24/Universidad_Nacional_de_Trujillo.png/500px-Universidad_Nacional_de_Trujillo.png"},
        {"UPAO", "Universidad Privada Antenor Orrego", "Trujillo",
         "https://upao.edu.pe/img/logo.jpg"},
        {"UNSAAC", "Universidad Nacional de San Antonio Abad del Cusco", "Cusco",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/c/c5/Escudo_UNSAAC.png/500px-Escudo_UNSAAC.png"},
        {"UC", "Universidad Continental", "Huancayo",
         "https://upload.wikimedia.org/wikipedia/commons/9/9b/Ucontinental-logotipo.png"},
        {"UNCP", "Universidad Nacional del Centro del Perú", "Huancayo",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/9/92/Escudo_UNCP.png/500px-Escudo_UNCP.png"},
        {"UNPRG", "Universidad Nacional Pedro Ruiz Gallo", "Lambayeque",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/3/3c/Escudo_de_la_Universidad_Nacional_Pedro_Ruiz_Gallo_-_SVG.svg/500px-Escudo_de_la_Universidad_Nacional_Pedro_Ruiz_Gallo_-_SVG.svg.png"},
        {"UNAP", "Universidad Nacional del Altiplano", "Puno",
         "https://thumb.wikimedia.org/wikipedia/commons/thumb/c/cb/Logo_UNAP.png/500px-Logo_UNAP.png"},
    };
    return kUniversidades;
}

std::vector<const Universidad*> buscar_universidades(std::string_view texto) {
    const std::string q = normalizar(texto);
    std::vector<const Universidad*> out;
    for (const auto& u : catalogo_universidades()) {
        if (normalizar(std::string(u.sigla) + " " + u.nombre + " " + u.ciudad).find(q) != std::string::npos)
            out.push_back(&u);
    }
    return out;
}

fs::path carpeta_logos_por_defecto() {
#ifdef _WIN32
    if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA")) return fs::path(local) / "informes" / "logos";
#else
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) return fs::path(xdg) / "informes" / "logos";
    if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".cache" / "informes" / "logos";
#endif
    std::error_code ec;
    return fs::temp_directory_path(ec) / "informes-logos";
}

fs::path obtener_logo(std::string_view sigla, const fs::path& carpeta, bool* descargado) {
    if (descargado) *descargado = false;
    const Universidad* uni = nullptr;
    for (const auto& u : catalogo_universidades())
        if (normalizar(u.sigla) == normalizar(sigla)) uni = &u;
    if (!uni)
        throw std::invalid_argument("universidad desconocida: '" + std::string(sigla) + "' (vea: informes logos)");

    std::error_code ec;
    for (const char* ext : {".png", ".jpg"}) {
        const fs::path p = carpeta / (std::string(uni->sigla) + ext);
        if (fs::is_regular_file(p, ec)) return p;
    }

    const auto curl = find_in_path("curl");
    if (!curl) throw std::runtime_error("se necesita 'curl' para descargar logos; o use --logo con su propia imagen");
    fs::create_directories(carpeta, ec);
    if (ec) throw std::runtime_error("no se pudo crear la carpeta de logos: " + ec.message());

    const fs::path parcial = carpeta / (std::string(uni->sigla) + ".parcial");
    auto texto = [](const fs::path& p) {
        const auto u = p.u8string();
        return std::string(u.begin(), u.end());
    };
    RunOptions opt;
    opt.argv = {texto(*curl), "-q",           // -q primero: ignora el .curlrc del usuario
                "--silent", "--show-error", "--fail", "--location", "--max-redirs", "3",
                "--proto", "=https", "--proto-redir", "=https", "--max-time", "30",
                "--max-filesize", "5242880", "--user-agent", "informes/0.1",
                "--output", texto(parcial), uni->url};
    opt.timeout = std::chrono::seconds(45);
    const RunResult r = run_process(opt);

    std::string ext;
    if (r.started && !r.timed_out && r.exit_code == 0) ext = extension_de_imagen(parcial);
    if (ext.empty()) {
        fs::remove(parcial, ec);
        throw std::runtime_error("no se pudo descargar el logo de " + std::string(uni->sigla) + ": " +
                                 (r.started ? r.output : r.error) + " (puede usar --logo con su propia imagen)");
    }
    const fs::path destino = carpeta / (std::string(uni->sigla) + ext);
    fs::rename(parcial, destino, ec);
    if (ec) throw std::runtime_error("no se pudo guardar el logo: " + ec.message());
    if (descargado) *descargado = true;
    return destino;
}

} // namespace informes
