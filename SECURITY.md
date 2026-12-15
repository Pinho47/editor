# Política de segurança

## Versões com suporte

Somente a versão mais recente publicada em *Releases* recebe correções de
segurança.

## Como reportar uma vulnerabilidade

**Não abra uma issue pública** para falhas de segurança. Use o recurso
*Report a vulnerability* na aba **Security** do repositório no GitHub (relatório
privado). Descreva o impacto, os passos para reproduzir e a versão do Editor e do
Windows. Remova dados pessoais de logs e mídias anexadas.

Áreas de maior sensibilidade: o atualizador remoto (verificação Ed25519,
manifesto e instalação), a abertura de arquivos `.editorproj` e a leitura de
mídias não confiáveis pelo FFmpeg.

Você receberá uma resposta assim que possível; o projeto é mantido de forma
voluntária e não há prazo contratual de correção.
