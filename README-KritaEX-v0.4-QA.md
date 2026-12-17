# KritaEX v0.4: validação no Windows

A referência de recuperação da v0.3 é o commit `ca3ed29805681dabf46eecc04a7e403e84166e76` e o build [#49983057367](https://github.com/lordbloxx/krita/actions/runs/49983057367). O ZIP validado da v0.3 tem 220635497 bytes e SHA-256 `a2872a18001cdfa3a691879ea07afb2c8947b9d62e8ecbb05ca7c4c1d1fd0bd4`. Não sobrescreva essa referência. Este documento descreve testes a executar, não resultados da v0.4.

## Matriz de aprovação

Execute em Windows 11 x64 com perfil novo e, separadamente, com uma cópia de um perfil v0.3. No perfil novo, extraia para uma pasta com espaços, sem Krita instalado e sem adicionar DLLs ao PATH. Não use desenhos originais para o teste de migração.

| Área | Resultado exigido |
| --- | --- |
| Inicialização | `KritaEX.exe` abre o pacote extraído; splash só com o logo oficial, sem texto ou espera artificial. O fluxo de abrir arquivos pela linha de comando e as opções de inicialização existentes continuam funcionando. |
| Início | Novo e Abrir chamam as ações nativas. Testar nenhum recente, um recente, rolagem com muitos, caminho longo, arquivo movido e reabertura por miniatura. |
| Tema | Alterar cor escura e clara em tempo real sem fechar janela ou documento. Cancelar restaura a cor inicial, confirmar persiste após reabrir, restaurar padrão volta ao vermelho. Testar com duas janelas e em ambos os perfis. |
| Área de desenho | Em 100%, 125% e 150% de escala, verificar foco, atalhos, abas, ferramentas à esquerda, Cor/Camadas à direita e pincéis abaixo. Alternar e recolher painéis, abrir workspace salvo e usar controles reais de tamanho, opacidade e CORRETOR. |
| Pincéis | Percorrer categorias e favoritos, selecionar por mouse e teclado, editar favoritos, adicionar um pincel e reabrir o app. Confirmar que o pincel selecionado pinta de verdade. |
| Caneta | Comparar v0.3 e v0.4 na mesma mesa, driver e API. Testar linhas rápidas/lentas, curvas, transições suaves de pressão, começo/fim do traço e CORRETOR ligado/desligado. Registrar Windows Ink e WinTab separadamente, indicando o hardware. |
| Arquivos | Abrir KRA da v0.3, salvar cópia com camadas, reabrir em ambas as versões e exportar PNG; verificar dimensões, camadas e resultado visual. Se houver Extended Canvas, verificar pixels fora da tela persistidos no KRA e excluídos na exportação. |
| RAM e resposta | Medir v0.3 e v0.4 sob as mesmas condições em um Windows de 4 GB: arranque, janela ociosa e documento de teste idêntico. Registrar memória privada/working set, pico e observações de atraso; não extrapolar hardware não testado. |
| Distribuição | Testar integridade, comparar bytes compactados e extraídos, registrar o que foi removido e executar novamente abertura e KRA após limpeza. Conferir DLLs, idiomas e licenças. ~100 MB é objetivo, não condição para remover recursos essenciais. |

Anexar capturas reais de início e área de desenho (mesma resolução/escala informadas), comparar lado a lado com os concepts e marcar cada verificação como passou, falhou ou não testada com dispositivo e evidência. Usar arte de teste sem dados privados. Uma execução automatizada do ZIP não demonstra usabilidade de tema, caneta ou consumo em 4 GB. Commits intermediários com validação direcionada não exigem build completo; disparar pipeline íntegra para o candidato a entrega.
