# Editor

Editor de vídeo desktop para Windows x64, desenvolvido por **Pinho** em C++20 e Qt Quick.
Reúne biblioteca de mídia, prévia acelerada por Direct3D 11, inspetor de
propriedades e timeline multi-trilha, com temas claro e escuro (preto e branco).
O projeto é open source sob GPLv3 ou posterior (`GPL-3.0-or-later`), com
Copyright © 2026 Pinho; veja [LICENSE](LICENSE) e [NOTICE](NOTICE).

![Ilustração da interface do Editor: mídia, prévia, propriedades e timeline](docs/interface.svg)

*Ilustração da interface (tema escuro); não é uma captura de tela real.*

## Recursos e interface

- **Mídias e projetos:** vídeo, áudio e imagem (incluindo vídeo de celular
  girado, pixels não quadrados e HDR convertido para SDR); salvamento atômico em
  `.editorproj`, detecção de alterações pendentes, recuperação automática
  (autosave), histórico completo de desfazer/refazer e religação de mídia
  ausente (**Localizar…** no painel Mídia).
- **Timeline multi-trilha (sem sobreposição na mesma faixa):** seleção, movimentação com snap, recorte nas bordas
  com pino fixo, ferramenta navalha, divisão no pino, cópia/colagem, duplicação,
  exclusão simples ou ripple, silenciamento, bloqueio de trilha e vínculo de
  áudio/vídeo.
- **Texto direto na prévia:** clique direito em área vazia da timeline para
  ancorar `+ Texto`, edição de fonte do sistema, cor (amostras + hex), animações
  de entrada/saída com prévia em loop no inspetor e movimentação/redimensionamento
  direto sobre o vídeo na prévia.
- **Efeitos e áudio:** transformação, recorte, espelhamento, opacidade, ajuste
  de cor, filtros (preto e branco, sépia, negativo), vinheta, zoom animado,
  fades arrastáveis, transições e mixagem de áudio em tempo real.
- **Prévia e desempenho:** aceleração Direct3D 11 com qualidade selecionável
  (Completa, 1/2 e 1/4), modo de priorização de fluidez, geração de proxies e
  trechos preparados em RAM ou disco.
- **Exportação MP4:** resolução do projeto, metade ou predefinições 16:9
  (720p, 1080p, 4K UHD), FPS inteiro ou fracionário (incluindo 23,976 / 29,970 /
  59,940 fps), bitrate alvo de 8 a 500 Mbps, codecs H.264, HEVC e AV1 em
  Automático, NVIDIA NVENC, AMD AMF, Intel Quick Sync ou Software (CPU),
  recuperação explícita **Tentar por CPU** quando a GPU recusa a configuração e
  áudio AAC configurável (64–320 kbps, 44,1/48/96 kHz, mono ou estéreo).

O caminho direto D3D11/NVENC atende cenas elegíveis; composições com múltiplas
camadas, texto ou efeitos utilizam composição GPU/CPU mantendo paridade visual.

## Usar o editor

1. Instale `Editor-0.1.0-x64-local-setup.exe` (gerado em `dist/` conforme
   [Compilar](docs/COMPILAR.md)) e abra o Editor pelo atalho, ou execute
   `build/Release/bin/editor.exe` no ambiente de desenvolvimento.
2. Crie um projeto em **Novo** (`Ctrl+N`) ou abra um `.editorproj` (`Ctrl+O`).
3. Use **Importar** (`Ctrl+I`) ou arraste arquivos locais para o painel **Mídia**.
   O botão **+** no cartão insere o clipe na timeline.
4. Na timeline, mova clipes, ajuste bordas ou use a navalha (`C`) e divisão (`S`).
   O botão **direito** do mouse em área vazia abre a inserção de `+ Texto`.
5. Ajuste opacidade, transformação, recorte, cor, efeitos, volume, texto e
   transições em **Propriedades**. Textos podem ser arrastados e redimensionados
   pelos quatro cantos diretamente na prévia (`Escape` cancela o gesto).
6. Salve o projeto (`Ctrl+S`) e abra **Exportar** (`Ctrl+E`). Use **Procurar...**
   para escolher pasta e nome do `.mp4`, ajuste vídeo/áudio e inicie.

## Atalhos

| Atalho | Ação |
| --- | --- |
| `Espaço` | Reproduzir / pausar |
| `←` / `→` | Voltar / avançar 1 quadro |
| `Shift+←` / `Shift+→` | Voltar / avançar 10 quadros |
| `Ctrl+←` / `Ctrl+→` | Voltar / avançar 1 segundo |
| `V` / `C` | Ferramenta Selecionar / alternar Navalha |
| `S` | Dividir clipe no pino |
| `U` | Desvincular áudio e vídeo |
| `Ctrl+C` / `Ctrl+V` | Copiar / colar clipe no pino |
| `Ctrl+D` | Duplicar clipe selecionado |
| `Ctrl+Z` / `Ctrl+Y` (`Ctrl+Shift+Z`) | Desfazer / refazer |
| `Delete` (`Backspace`) / `Shift+Delete` | Excluir / excluir e fechar espaço |
| `Ctrl+N` / `Ctrl+O` | Novo projeto / abrir projeto |
| `Ctrl+I` | Importar mídia |
| `Ctrl+S` / `Ctrl+Shift+S` | Salvar / salvar como |
| `Ctrl+E` / `Ctrl+F` | Exportar / buscar mídia |
| `Ctrl+1` / `Ctrl+2` | Mostrar ou ocultar Mídia / Propriedades |
| `Alt+Enter` / `F11` | Propriedades do projeto / tela cheia |

## Desenvolvimento e redistribuição

O ambiente de build usa Windows x64, MSVC (C++20), CMake/Ninja, Qt 6.8.3 e
FFmpeg 9.0.1. Defina antes `EDITOR_QT_DIR` e `EDITOR_FFMPEG_DIR` (veja
[Compilar](docs/COMPILAR.md)):

```powershell
$env:EDITOR_QT_DIR = 'C:\deps\Qt\6.8.3\msvc2022_64'
$env:EDITOR_FFMPEG_DIR = 'C:\deps\ffmpeg'
.\scripts\build.ps1 -Config Release -Clean
.\scripts\build.ps1 -Config Release -RunTests
```

Para incluir o teste físico de saída/loopback WASAPI, defina
`EDITOR_TEST_ALLOW_AUDIO_OUTPUT=1` antes de rodar a suíte. Use `-DBUILD_TESTING=OFF`
para compilar apenas o aplicativo. Consulte [Compilar](docs/COMPILAR.md).

Os artefatos de redistribuição em `dist/` reúnem o instalador Windows x64, os
fontes do Editor (`Editor-0.1.0-source.zip`), o conjunto completo com as fontes
correspondentes das dependências (`Editor-0.1.0-open-source-candidate.zip`), o
kit de aceite independente (`Editor-0.1.0-windows-validation.zip`) e os arquivos
`.sha256`. Veja [Distribuição](docs/DISTRIBUICAO.md). Para contribuir, veja
[CONTRIBUTING](CONTRIBUTING.md); para reportar falhas de segurança,
[SECURITY](SECURITY.md).

O sistema de atualização remota via GitHub Releases com assinatura Ed25519
permanece desativado por padrão até configurar repositório e chave pública
oficiais em `packaging/release-settings.json`.
