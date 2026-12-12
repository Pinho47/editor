# Contribuir com o Editor

O projeto usa C++20, Qt Quick e GPL-3.0-or-later. Consulte `docs/COMPILAR.md`
para o ambiente local e `docs/DISTRIBUICAO.md` para build público e releases.

Falhas de segurança devem ser reportadas em privado; veja [SECURITY.md](SECURITY.md).

Para compilar e testar, siga [docs/COMPILAR.md](docs/COMPILAR.md); os scripts usam
variáveis `EDITOR_*` em vez de caminhos fixos. Todo arquivo novo deve ter o
cabeçalho SPDX (`SPDX-FileCopyrightText: 2026 Pinho` e
`SPDX-License-Identifier: GPL-3.0-or-later`).

Abra uma issue descrevendo o problema, os passos para reproduzir, a versão do
Windows e do Editor. Remova informações pessoais de logs e mídias anexadas.
Para uma contribuição, crie uma branch e envie um pull request com a mudança,
a motivação e os testes executados. Alterações de comportamento devem ter
regressões que exercitem o resultado esperado.

Não inclua builds, vídeos, projetos pessoais, tokens, chaves de assinatura ou
credenciais. Alterações no updater precisam preservar verificação criptográfica,
confirmação para instalar e proteção de projetos abertos.

Os testes de pull requests não acessam segredos de release. Somente responsáveis
pelo projeto preparam tags e publicam releases revisadas. Não são exigidos
certificados comerciais dos colaboradores.
