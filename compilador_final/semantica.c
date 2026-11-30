#include "semantica.h"
#include "erros.h"
#include "tabela.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static TipoDado tipoFuncaoAtual = TipoVoid;
static const char *nomeFuncaoAtual = "";

static void erroTipo(NoAST *no, const char *mensagem) {
    reportarErro(FASE_SEMANTICA, no != NULL ? no->linha : 0,
                 mensagem, NULL);
}

static TipoDado analisarExpressao(NoAST *no);
static void analisarComando(NoAST *comando);

// Verifica se um comando garante que todos os caminhos possíveis de execução terminem em um return.
static bool todosCaminhosRetornam(NoAST *no) {
    if (no == NULL) {
        return false;
    }

    switch (no->kind) {

        case NO_RETURN:
            return true;

        case NO_COMPOSTO: {
            //Percorre os comandos do bloco em ordem.
            // Se algum comando garantir o retorno, o bloco também garante o retorno
            for (NoAST *comando = no->filho[1];
                 comando != NULL;
                 comando = comando->irmao) {

                if (todosCaminhosRetornam(comando)) {
                    return true;
                }
            }

            return false;
        }

        case NO_IF:
            // Um if só garante retorno quando possui else e ambos os ramos garantem retorno.
            if (no->filho[2] == NULL) {
                return false;
            }

            return todosCaminhosRetornam(no->filho[1]) &&
                   todosCaminhosRetornam(no->filho[2]);

        case NO_WHILE:
            //Não podemos garantir que o laço será executado
            return false;

        default:
            //Expressões, atribuições e chamadas não garantem que a função retornará um valor.
            return false;
    }
}

static bool ehTipoInt(TipoDado tipo) {
    return tipo == TipoInt;
}

static void analisarDeclaracaoVar(NoAST *no) {
    if (no == NULL) return;

    if (no->tipoDecl == TipoVoid) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Variavel nao pode ter tipo void",
                     no->nome);
        no->tipo = TipoErro;
        return;
    }

    if (no->ehArray) {
        if (no->valor <= 0) {
            reportarErro(FASE_SEMANTICA, no->linha,
                         "Tamanho de vetor deve ser maior que zero",
                         no->nome);
        }
        no->tipo = TipoArray;
        if (!inserirSimbolo(no->nome, TipoArray, CAT_VARIAVEL,
                            no->valor, no->linha)) {
            reportarErro(FASE_SEMANTICA, no->linha,
                         "Declaracao duplicada de identificador",
                         no->nome);
        }
        return;
    }

    no->tipo = no->tipoDecl;
    if (!inserirSimbolo(no->nome, no->tipoDecl, CAT_VARIAVEL,
                        0, no->linha)) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Declaracao duplicada de identificador",
                     no->nome);
    }
}

static void analisarComposto(NoAST *no) {
    if (no == NULL) return;

    entrarEscopo("bloco");

    for (NoAST *decl = no->filho[0]; decl != NULL; decl = decl->irmao) {
        if (decl->kind == NO_DECL_VAR) {
            analisarDeclaracaoVar(decl);
        }
    }

    for (NoAST *comando = no->filho[1]; comando != NULL;
         comando = comando->irmao) {
        analisarComando(comando);
    }

    sairEscopo();
}

static TipoDado analisarVar(NoAST *no) {
    Simbolo *simbolo = buscarSimbolo(no->nome);
    if (simbolo == NULL) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Identificador nao declarado",
                     no->nome);
        no->tipo = TipoErro;
        return TipoErro;
    }

    if (simbolo->categoria == CAT_FUNCAO) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Nome de funcao usado como variavel",
                     no->nome);
        no->tipo = TipoErro;
        return TipoErro;
    }

    if (no->filho[0] != NULL) {
        TipoDado tipoIndice = analisarExpressao(no->filho[0]);
        if (simbolo->tipo != TipoArray) {
            reportarErro(FASE_SEMANTICA, no->linha,
                         "Identificador nao corresponde a um vetor",
                         no->nome);
        }
        if (tipoIndice != TipoInt && tipoIndice != TipoErro) {
            reportarErro(FASE_SEMANTICA, no->linha,
                         "Indice de vetor deve ser inteiro",
                         no->nome);
        }
        no->tipo = TipoInt;
        return TipoInt;
    }

    no->tipo = simbolo->tipo;
    return simbolo->tipo;
}

static TipoDado analisarChamada(NoAST *no) {
    Simbolo *funcao = buscarSimbolo(no->nome);
    if (funcao == NULL || funcao->categoria != CAT_FUNCAO) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Funcao nao declarada",
                     no->nome);
        no->tipo = TipoErro;
        return TipoErro;
    }

    int qtdArgumentos = 0;
    NoAST *argumento = no->filho[0];
    for (NoAST *atual = argumento; atual != NULL; atual = atual->irmao) {
        TipoDado tipoArgumento = analisarExpressao(atual);
        if (qtdArgumentos < funcao->qtdParams) {
            TipoDado tipoEsperado = funcao->tiposParams[qtdArgumentos];
            if (tipoArgumento != TipoErro &&
                tipoArgumento != tipoEsperado) {
                char detalhe[96];
                snprintf(detalhe, sizeof(detalhe),
                         "argumento %d de %s",
                         qtdArgumentos + 1, no->nome);
                reportarErro(FASE_SEMANTICA, atual->linha,
                             "Tipo de argumento incompativel",
                             detalhe);
            }
        }
        qtdArgumentos++;
    }

    if (qtdArgumentos != funcao->qtdParams) {
        char detalhe[96];
        snprintf(detalhe, sizeof(detalhe),
                 "esperados=%d, informados=%d",
                 funcao->qtdParams, qtdArgumentos);
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Numero incorreto de argumentos",
                     detalhe);
    }

    no->tipo = funcao->tipoRetorno;
    return funcao->tipoRetorno;
}

static TipoDado analisarExpressao(NoAST *no) {
    if (no == NULL) return TipoVoid;

    switch (no->kind) {
        case NO_LITERAL:
            no->tipo = TipoInt;
            return TipoInt;

        case NO_VAR:
            return analisarVar(no);

        case NO_CHAMADA:
            return analisarChamada(no);

        case NO_ATRIBUICAO: {
            NoAST *destino = no->filho[0];
            NoAST *origem = no->filho[1];
            TipoDado tipoDestino = TipoErro;
            TipoDado tipoOrigem = analisarExpressao(origem);

            if (destino != NULL && destino->kind == NO_VAR) {
                tipoDestino = analisarVar(destino);
                if (tipoDestino == TipoArray) {
                    reportarErro(FASE_SEMANTICA, destino->linha,
                                 "Vetor nao pode ser usado sem indice no lado esquerdo",
                                 destino->nome);
                    tipoDestino = TipoErro;
                }
            } else if (destino != NULL) {
                reportarErro(FASE_SEMANTICA, destino->linha,
                             "Lado esquerdo da atribuicao deve ser uma variavel",
                             NULL);
            }

            if (tipoDestino == TipoInt &&
                tipoOrigem != TipoInt && tipoOrigem != TipoErro) {
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Tipo incompativel na atribuicao",
                             NULL);
            }

            no->tipo = (tipoDestino == TipoInt &&
                        tipoOrigem == TipoInt) ? TipoInt : TipoErro;
            return no->tipo;
        }

        case NO_OP_BINARIO: {
            TipoDado tipoEsq = analisarExpressao(no->filho[0]);
            TipoDado tipoDir = analisarExpressao(no->filho[1]);

            if (tipoEsq != TipoInt || tipoDir != TipoInt) {
                if (tipoEsq != TipoErro && tipoDir != TipoErro) {
                    reportarErro(FASE_SEMANTICA, no->linha,
                                 "Operacao binaria requer operandos inteiros",
                                 nomeOperador(no->op));
                }
                no->tipo = TipoErro;
                return TipoErro;
            }

            no->tipo = TipoInt;
            return TipoInt;
        }

        default:
            no->tipo = TipoErro;
            return TipoErro;
    }
}

static void analisarComando(NoAST *comando) {
    if (comando == NULL) return;

    switch (comando->kind) {
        case NO_COMPOSTO:
            analisarComposto(comando);
            break;

        case NO_IF:
            analisarExpressao(comando->filho[0]);
            if (!ehTipoInt(comando->filho[0]->tipo) &&
                comando->filho[0]->tipo != TipoErro) {
                erroTipo(comando->filho[0],
                         "Expressao de if deve produzir um inteiro");
            }
            analisarComando(comando->filho[1]);
            analisarComando(comando->filho[2]);
            break;

        case NO_WHILE:
            analisarExpressao(comando->filho[0]);
            if (!ehTipoInt(comando->filho[0]->tipo) &&
                comando->filho[0]->tipo != TipoErro) {
                erroTipo(comando->filho[0],
                         "Expressao de while deve produzir um inteiro");
            }
            analisarComando(comando->filho[1]);
            break;

        case NO_RETURN: {
            NoAST *expr = comando->filho[0];
            if (tipoFuncaoAtual == TipoVoid) {
                if (expr != NULL) {
                    analisarExpressao(expr);
                    reportarErro(FASE_SEMANTICA, comando->linha,
                                 "Funcao void nao pode retornar valor",
                                 nomeFuncaoAtual);
                }
                comando->tipo = TipoVoid;
            } else {
                if (expr == NULL) {
                    reportarErro(FASE_SEMANTICA, comando->linha,
                                 "Funcao int deve retornar um valor",
                                 nomeFuncaoAtual);
                    comando->tipo = TipoErro;
                } else {
                    TipoDado tipoExpr = analisarExpressao(expr);
                    if (tipoExpr != TipoInt) {
                        if (tipoExpr != TipoErro) {
                            reportarErro(FASE_SEMANTICA, comando->linha,
                                         "Tipo de retorno incompativel",
                                         nomeFuncaoAtual);
                        }
                        comando->tipo = TipoErro;
                    } else {
                        comando->tipo = TipoInt;
                    }
                }
            }
            break;
        }

        case NO_ATRIBUICAO:
        case NO_OP_BINARIO:
        case NO_VAR:
        case NO_LITERAL:
        case NO_CHAMADA:
            analisarExpressao(comando);
            break;

        case NO_DECL_VAR:
        case NO_DECL_FUNC:
        case NO_PARAM:
            break;
    }
}

static void analisarDeclaracaoFuncao(NoAST *no) {
    TipoDado tipoRetorno = no->tipoDecl;
    no->tipo = tipoRetorno;

    if (tipoRetorno != TipoInt && tipoRetorno != TipoVoid) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Tipo de retorno invalido",
                     no->nome);
    }

    bool inserida = inserirSimbolo(no->nome, tipoRetorno,
                                   CAT_FUNCAO, 0, no->linha);
    if (!inserida) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Declaracao duplicada de identificador",
                     no->nome);
    }

    Simbolo *funcao = buscarSimboloEscopoAtual(no->nome);
    TipoDado tipoFuncaoAnterior = tipoFuncaoAtual;
    const char *nomeAnterior = nomeFuncaoAtual;
    tipoFuncaoAtual = tipoRetorno;
    nomeFuncaoAtual = no->nome;

    entrarEscopo(no->nome);

    for (NoAST *param = no->filho[0]; param != NULL;
         param = param->irmao) {
        if (param->tipoDecl == TipoVoid) {
            reportarErro(FASE_SEMANTICA, param->linha,
                         "Parametro nao pode ter tipo void",
                         param->nome);
            param->tipo = TipoErro;
            continue;
        }

        TipoDado tipoParam = param->ehArray ? TipoArray : param->tipoDecl;
        param->tipo = tipoParam;
        if (!inserirSimbolo(param->nome, tipoParam, CAT_PARAMETRO,
                            param->ehArray ? 0 : 0, param->linha)) {
            reportarErro(FASE_SEMANTICA, param->linha,
                         "Parametro declarado mais de uma vez",
                         param->nome);
        }
        if (funcao != NULL) {
            registrarParametroFuncao(funcao, tipoParam);
        }
    }

    if (no->filho[1] != NULL) {
        analisarComposto(no->filho[1]);
    }

    if (tipoRetorno == TipoInt && !todosCaminhosRetornam(no->filho[1])) {
        reportarErro(FASE_SEMANTICA, no->linha,
                    "Funcao int nao retorna valor em todos os caminhos",
                    no->nome);
    }

    sairEscopo();
    tipoFuncaoAtual = tipoFuncaoAnterior;
    nomeFuncaoAtual = nomeAnterior;
}

void analisarSemantica(NoAST *raiz) {
    inicializarTabelaSimbolos();
    tipoFuncaoAtual = TipoVoid;
    nomeFuncaoAtual = "";

    for (NoAST *declaracao = raiz; declaracao != NULL;
         declaracao = declaracao->irmao) {
        if (declaracao->kind == NO_DECL_VAR) {
            analisarDeclaracaoVar(declaracao);
        } else if (declaracao->kind == NO_DECL_FUNC) {
            analisarDeclaracaoFuncao(declaracao);
        }
    }
}
