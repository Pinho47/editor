# Textos e proveniência

Textos integrais, sem alterações:

- GPL-3.0 e LGPL-3.0: Qt qtbase, tag v6.8.3, diretório LICENSES: https://github.com/qt/qtbase/tree/v6.8.3/LICENSES
- LGPL-2.1: https://github.com/FFmpeg/FFmpeg/blob/master/COPYING.LGPLv2.1
- A licença da fonte Inter é copiada de ui/qml/fonts/OFL.txt durante o empacotamento. A Inter também é embutida no instalador, para exibir o assistente (carregada só durante a instalação).

O pacote inclui os SBOMs do Qt instalado e os avisos disponíveis no toolchain MSYS2.
O aviso de copyright e a declaração GPL-3.0-or-later do Editor estão em
`NOTICE`; os arquivos-fonte usam identificadores SPDX. O Editor foi licenciado
sob GPLv3 ou posterior por decisão do autor e seu código-fonte acompanha o
instalador. As fontes das dependências acompanham o conjunto de distribuição em
third-party-sources/, conforme o inventário packaging/third-party-inventory.json. As licenças dos componentes de terceiros
permanecem aplicáveis. A configuração e a licença do FFmpeg efetivamente
empacotado são registradas em dist/package-manifest.json.
