// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef NDEBUG
#undef NDEBUG  
#endif
#include <cassert>

#include "hardware/GpuDiscoveryService.h"
#include <iostream>

using namespace editor::hardware;

int main() {
    std::cout << "[TestGpuDiscovery] Iniciando testes de enumeração DXGI...\n";

    GpuDiscoveryService discovery;
    auto adapters = discovery.enumerateAdapters();

    std::cout << "Adaptadores encontrados: " << adapters.size() << "\n";
    for (size_t i = 0; i < adapters.size(); ++i) {
        const auto& a = adapters[i];
        std::cout << "  [" << i << "] " << a.name
                  << " | Fabricante: " << a.vendorString()
                  << " | VRAM: " << a.dedicatedVideoMemoryMB() << " MB"
                  << " | Software: " << (a.isSoftware ? "Sim" : "Nao")
                  << "\n";
    }

    assert(!adapters.empty());

    auto primary = discovery.getPrimaryHardwareAdapter();
    if (primary) {
        std::cout << "Adaptador primario de hardware detectado: " << primary->name << "\n";
    } else {
        std::cout << "Nenhum adaptador dedicado encontrado (apenas adaptador de software).\n";
    }

    std::cout << "[TestGpuDiscovery] Sucesso!\n";
    return 0;
}
