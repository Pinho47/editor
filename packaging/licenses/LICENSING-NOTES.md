# Conferência de licenças — 25/10/2026

O Editor usa GPL-3.0-or-later por decisão do autor. Os componentes externos
mantêm suas próprias licenças; o inventário preserva os identificadores
originais fornecidos pelos pacotes, mesmo quando são genéricos.

Foram conferidos diretamente nas fontes distribuídas:

| Componente | Evidência no pacote fonte | Declaração do cabeçalho |
| --- | --- | --- |
| JBIG-KIT 2.1 | libjbig/jbig.c | GPL versão 2 ou posterior |
| x264 b35605a | x264.h, commit incluído no repositório do pacote | GPL versão 2 ou posterior |
| x265 4.3 | source/x265.h | GPL versão 2 ou posterior |
| Xvid 1.3.7 | src/xvid.h | GPL versão 2 ou posterior |

Isso esclarece os rótulos `GPL`, `custom` e `GPL-2.0` desses pacotes no inventário,
sem alterar os metadados originais. Os avisos extraídos, receitas de compilação
e fontes correspondentes acompanham o conjunto de distribuição.

Os módulos Qt usam as fontes oficiais 6.8.3, com seus checksums oficiais
conferidos, e acompanham os SBOMs do Qt instalado. A fonte Inter mantém OFL.
Os runtimes Microsoft e D3DCompiler são arquivos redistribuíveis de sistema,
com seus próprios termos; não são relicenciados pelo Editor.

O pacote visa Windows x64 e Direct3D 11. O Mesa opcional opengl32sw.dll não é
incluído. Não há componentes com `--enable-nonfree` na configuração FFmpeg
registrada no manifesto. Esta conferência não inclui parecer sobre patentes de
codecs nem substitui os termos integrais das licenças fornecidas.
