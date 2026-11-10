// Binario del experimento: lee los tres CSV limpios, ejecuta todos los escenarios y escribe los
// resultados. Toda la lógica está en `experiment`, aquí solo hay entrada y salida.
//
// Uso: tfg <carpeta_con_prices_benchmark_riskfree> <carpeta_de_salida>

#include <exception>
#include <iostream>

#include "experiment.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "Uso: " << (argc > 0 ? argv[0] : "tfg") << " <carpeta_datos> <carpeta_salida>\n"
              << "  carpeta_datos: debe contener prices.csv, benchmark.csv y riskfree.csv\n";
    return 2;
  }
  try {
    const tfg::MarketData data = tfg::load_market_data(argv[1]);
    const tfg::Schedule schedule = tfg::build_schedule(data);
    std::cout << "Datos: " << data.n_assets() << " acciones, " << data.n_days() << " sesiones\n";
    const tfg::Report report =
        tfg::run_experiment(data, schedule, tfg::ExperimentOptions{}, [](const std::string& line) {
          std::cout << line << std::endl;
        });
    const std::vector<tfg::OutputFile> files = tfg::render_outputs(data, report);
    tfg::write_outputs(argv[2], files);
    for (const tfg::OutputFile& f : files) {
      std::cout << "Escrito " << argv[2] << "/" << f.name << " (" << f.content.size() << " bytes)\n";
    }
  } catch (const std::exception& e) {
    std::cerr << "Error: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
