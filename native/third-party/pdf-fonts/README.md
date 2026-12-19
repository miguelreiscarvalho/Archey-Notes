# Fontes de substituição para PDF no Windows

## Problema encontrado

O leitor usado pelo editor é Poppler. O pacote portátil anterior tinha as bibliotecas e os mapas de caracteres, mas não tinha `share/fonts`. No backend Windows, Poppler procura fontes padrão nessa pasta e depois nas fontes do Windows. Sua tabela de `Symbol` procura `s050000l.pfb`/`.pfa` ou StandardSymbolsPS, e não simplesmente qualquer fonte com letras gregas. Isso é compatível com o erro `No display font for 'Symbol'` encontrado nos casos anteriores.

## Implementação

São fornecidas as 14 fontes padrão de PDF, provenientes de URW Base35 20200910, em formato PostScript Type1 ASCII. Os nomes dos arquivos são os aliases esperados pelo Poppler no Windows. O conteúdo das fontes não foi modificado. `FontMap.json` registra origem, tamanho e SHA-256 de cada arquivo. `LICENSE` e `COPYING` preservam a AGPL-3.0 e a exceção de incorporação em documentos PDF/PostScript.

- `s050000l.pfa`: Symbol, incluindo letras gregas e símbolos matemáticos padrão.
- `d050000l.pfa`: ZapfDingbats, sem substituir indevidamente Wingdings.
- Variantes padrão de Courier, Helvetica e Times: fontes compatíveis de substituição para esses nomes.

O componente é instalado em `share/fonts` **dentro do aplicativo**. Não instala fontes no Windows, não altera o registro e não muda a interface. A correção fica no mecanismo de substituição do leitor e é utilizada pelos caminhos nativos de abertura, fundos PDF em XOPP e exportação que usam o mesmo Poppler. Nenhum PDF é reescrito, rasterizado, enviado ou substituído; fontes já incorporadas ao documento continuam sendo utilizadas normalmente.

O patch CMake copia essas fontes e suas licenças em todas as futuras instalações Windows. `Install-PdfFonts.ps1` aplica os mesmos arquivos ao runtime selecionado pelo manifesto do laboratório, com conferência de hashes e backup de eventuais arquivos já existentes. Reinicie completamente a Mesa/editor: Poppler guarda em memória a descoberta inicial das fontes.

## Aplicar ao laboratório e ao código-fonte

Para atualizar o runtime selecionado em `profile/editor-runtime.json`:

```powershell
.\pdf-compat\Install-PdfFonts.ps1
```

No código-fonte nativo, copie `fonts/`, `LICENSE`, `COPYING`, `README.md` e `FontMap.json` desta pasta para `third-party/pdf-fonts/`, e aplique `native-fonts.patch` na raiz do repositório nativo, se a alteração ainda não estiver presente. Esse patch complementa `study-ui/native-workspace.patch`. As instalações Windows feitas pelo CMake passam a incluir os recursos, sem recompilar bibliotecas de PDF. `fetch-fonts.py` permite obter novamente os arquivos da versão upstream fixada; o download não faz parte da inicialização do aplicativo.

## Limitações

Esta mudança fornece as fontes padrão ausentes; não recupera automaticamente conteúdo que já esteja com códigos, mapas ToUnicode ou fontes incorporadas corrompidos. Fontes especiais como MT Extra, Wingdings, fontes personalizadas de matemática ou caracteres fora do conjunto fornecido ainda podem precisar do arquivo original da fonte ou de uma correção específica. Não é uma promessa de compatibilidade perfeita com qualquer PDF.

Não foram executados testes funcionais nem renderizações, conforme pedido anterior do usuário. A implementação foi baseada na configuração e nas dependências presentes e na análise estática do leitor; nenhum PDF de exemplo novo foi fornecido para confirmar o resultado visual do caso atual.

## Referências

- Backend Windows do Poppler: https://skia.googlesource.com/third_party/poppler/+/HEAD/poppler/GlobalParamsWin.cc
- Relocação dos diretórios do Poppler: https://skia.googlesource.com/third_party/poppler/+/HEAD/poppler/GlobalParams.cc
- Compilação MSYS2 usada pelo laboratório: https://github.com/msys2/MINGW-packages/blob/master/mingw-w64-poppler/PKGBUILD
- Fontes e fontes originais dos programas Type1: https://github.com/ArtifexSoftware/urw-base35-fonts/tree/20200910
