#include "semantica.h"
#include "tabela.h"
#include "erros.h"
#include <stdio.h>
#include <string.h>

static TipoDado tipoRetornoAtual = TipoVoid;

static void analisarDeclaracaoVar(NoAST *no);
static void analisarDeclaracaoFunc(NoAST *no);
static void analisarBloco(NoAST *bloco, bool criarNovoEscopo);
static void analisarComando(NoAST *no);
static TipoDado analisarExpressao(NoAST *no);

static void registrarFuncoesPreDefinidas(void) {
    inserirSimbolo("input", TipoInt, CAT_FUNCAO, 0, 0);

    if (inserirSimbolo("output", TipoVoid, CAT_FUNCAO, 0, 0)) {
        Simbolo *sOutput = buscarSimboloEscopoAtual("output");
        registrarParametroFuncao(sOutput, TipoInt);
    }
}

static void analisarDeclaracaoVar(NoAST *no) {
    if (no == NULL) return;

    if (no->tipoDecl == TipoVoid) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Variavel nao pode ser declarada com tipo void", no->nome);
        no->tipo = TipoErro;
        return;
    }

    if (no->ehArray && no->valor <= 0) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Tamanho do vetor deve ser maior que zero", no->nome);
        no->tipo = TipoErro;
        return;
    }

    TipoDado tipoVar = no->ehArray ? TipoArray : TipoInt;

    if (buscarSimboloEscopoAtual(no->nome) != NULL) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Identificador ja declarado neste escopo", no->nome);
        no->tipo = TipoErro;
        return;
    }

    if (!inserirSimbolo(no->nome, tipoVar, CAT_VARIAVEL,
                        no->ehArray ? no->valor : 0, no->linha)) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Limite maximo da tabela de simbolos atingido", no->nome);
        no->tipo = TipoErro;
        return;
    }

    no->tipo = tipoVar;
    no->simbolo = buscarSimboloEscopoAtual(no->nome);
}

static void analisarDeclaracaoFunc(NoAST *no) {
    if (no == NULL) return;

    bool funcInserida = false;
    Simbolo *funcSimb = NULL;

    if (buscarSimboloEscopoAtual(no->nome) != NULL) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Funcao ou identificador ja declarado no escopo global", no->nome);
        no->tipo = TipoErro;
    } else if (!inserirSimbolo(no->nome, no->tipoDecl, CAT_FUNCAO, 0, no->linha)) {
        reportarErro(FASE_SEMANTICA, no->linha,
                     "Limite maximo da tabela de simbolos atingido", no->nome);
        no->tipo = TipoErro;
    } else {
        funcInserida = true;
        funcSimb = buscarSimboloEscopoAtual(no->nome);
        no->tipo = TipoFuncao;
        no->simbolo = funcSimb;
    }

    entrarEscopo(no->nome);

    for (NoAST *p = no->filho[0]; p != NULL; p = p->irmao) {
        if (p->tipoDecl == TipoVoid) {
            reportarErro(FASE_SEMANTICA, p->linha,
                         "Parametro nao pode ter tipo void", p->nome);
            p->tipo = TipoErro;
            continue;
        }

        TipoDado tipoParam = p->ehArray ? TipoArray : TipoInt;

        if (buscarSimboloEscopoAtual(p->nome) != NULL) {
            reportarErro(FASE_SEMANTICA, p->linha,
                         "Parametro duplicado na declaracao da funcao", p->nome);
            p->tipo = TipoErro;
        } else if (!inserirSimbolo(p->nome, tipoParam, CAT_PARAMETRO, 0, p->linha)) {
            reportarErro(FASE_SEMANTICA, p->linha,
                         "Limite maximo da tabela de simbolos atingido", p->nome);
            p->tipo = TipoErro;
        } else {
            p->tipo = tipoParam;
            p->simbolo = buscarSimboloEscopoAtual(p->nome);
        }

        if (funcInserida && funcSimb != NULL) {
            if (funcSimb->qtdParams >= MAX_PARAMS) {
                reportarErro(FASE_SEMANTICA, p->linha,
                             "Numero maximo de parametros excedido na funcao", no->nome);
            } else {
                registrarParametroFuncao(funcSimb, tipoParam);
            }
        }
    }

    TipoDado retornoAnterior = tipoRetornoAtual;
    tipoRetornoAtual = no->tipoDecl;

    analisarBloco(no->filho[1], false);

    tipoRetornoAtual = retornoAnterior;
    sairEscopo();
}

static void analisarBloco(NoAST *bloco, bool criarNovoEscopo) {
    if (bloco == NULL) return;

    if (criarNovoEscopo) {
        entrarEscopo("bloco");
    }

    for (NoAST *decl = bloco->filho[0]; decl != NULL; decl = decl->irmao) {
        analisarDeclaracaoVar(decl);
    }

    for (NoAST *cmd = bloco->filho[1]; cmd != NULL; cmd = cmd->irmao) {
        analisarComando(cmd);
    }

    if (criarNovoEscopo) {
        sairEscopo();
    }
}

static void analisarComando(NoAST *no) {
    if (no == NULL) return;

    switch (no->kind) {
        case NO_COMPOSTO:
            analisarBloco(no, true);
            break;

        case NO_IF: {
            TipoDado tCond = analisarExpressao(no->filho[0]);
            if (tCond != TipoInt && tCond != TipoBool && tCond != TipoErro) {
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Condicao do comando 'if' deve ser inteira ou booleana",
                             nomeTipo(tCond));
            }
            analisarComando(no->filho[1]);
            if (no->filho[2] != NULL) {
                analisarComando(no->filho[2]);
            }
            break;
        }

        case NO_WHILE: {
            TipoDado tCond = analisarExpressao(no->filho[0]);
            if (tCond != TipoInt && tCond != TipoBool && tCond != TipoErro) {
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Condicao do comando 'while' deve ser inteira ou booleana",
                             nomeTipo(tCond));
            }
            analisarComando(no->filho[1]);
            break;
        }

        case NO_RETURN:
            if (no->filho[0] == NULL) {
                if (tipoRetornoAtual != TipoVoid) {
                    reportarErro(FASE_SEMANTICA, no->linha,
                                 "Funcao com retorno 'int' deve retornar um valor", NULL);
                    no->tipo = TipoErro;
                } else {
                    no->tipo = TipoVoid;
                }
            } else {
                TipoDado tExpr = analisarExpressao(no->filho[0]);
                if (tipoRetornoAtual == TipoVoid) {
                    reportarErro(FASE_SEMANTICA, no->linha,
                                 "Funcao 'void' nao pode retornar valor", NULL);
                    no->tipo = TipoErro;
                } else if (tExpr != TipoInt && tExpr != TipoErro) {
                    reportarErro(FASE_SEMANTICA, no->linha,
                                 "Tipo da expressao de retorno incompativel com 'int'",
                                 nomeTipo(tExpr));
                    no->tipo = TipoErro;
                } else {
                    no->tipo = (tExpr == TipoErro) ? TipoErro : TipoInt;
                }
            }
            break;

        default:
            analisarExpressao(no);
            break;
    }
}

static TipoDado analisarExpressao(NoAST *no) {
    if (no == NULL) return TipoVoid;

    switch (no->kind) {
        case NO_LITERAL:
            no->tipo = TipoInt;
            return TipoInt;

        case NO_VAR: {
            Simbolo *s = buscarSimbolo(no->nome);
            if (s == NULL) {
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Variavel nao declarada", no->nome);
                if (no->filho[0] != NULL) {
                    analisarExpressao(no->filho[0]);
                }
                no->tipo = TipoErro;
                return TipoErro;
            }

            if (s->categoria == CAT_FUNCAO) {
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Nome de funcao usado como variavel", no->nome);
                no->tipo = TipoErro;
                return TipoErro;
            }

            no->simbolo = s;

            if (no->filho[0] != NULL) {
                TipoDado tIdx = analisarExpressao(no->filho[0]);

                if (s->tipo != TipoArray) {
                    reportarErro(FASE_SEMANTICA, no->linha,
                                 "Tentativa de indexar variavel que nao e vetor", no->nome);
                    no->tipo = TipoErro;
                    return TipoErro;
                }

                if (tIdx != TipoInt && tIdx != TipoErro) {
                    reportarErro(FASE_SEMANTICA, no->linha,
                                 "Indice do vetor deve ser do tipo int", no->nome);
                    no->tipo = TipoErro;
                    return TipoErro;
                }

                no->tipo = (tIdx == TipoErro) ? TipoErro : TipoInt;
                return no->tipo;
            }

            no->tipo = s->tipo;
            return no->tipo;
        }

        case NO_ATRIBUICAO: {
            TipoDado tDest = analisarExpressao(no->filho[0]);
            TipoDado tOrig = analisarExpressao(no->filho[1]);

            if (tDest == TipoErro || tOrig == TipoErro) {
                no->tipo = TipoErro;
                return TipoErro;
            }

            if (tDest == TipoArray) {
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Nao e permitido atribuir diretamente a um vetor inteiro",
                             no->filho[0]->nome);
                no->tipo = TipoErro;
                return TipoErro;
            }

            if (tDest != TipoInt || tOrig != TipoInt) {
                char detalhe[128];
                snprintf(detalhe, sizeof(detalhe), "%s = %s", nomeTipo(tDest), nomeTipo(tOrig));
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Tipos incompativeis na atribuicao (esperado TipoInt = TipoInt)",
                             detalhe);
                no->tipo = TipoErro;
                return TipoErro;
            }

            no->tipo = TipoInt;
            return TipoInt;
        }

        case NO_OP_BINARIO: {
            TipoDado tEsq = analisarExpressao(no->filho[0]);
            TipoDado tDir = analisarExpressao(no->filho[1]);

            if (tEsq == TipoErro || tDir == TipoErro) {
                no->tipo = TipoErro;
                return TipoErro;
            }

            if (tEsq != TipoInt || tDir != TipoInt) {
                char detalhe[128];
                snprintf(detalhe, sizeof(detalhe), "%s %s %s",
                         nomeTipo(tEsq), nomeOperador(no->op), nomeTipo(tDir));
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Operandos do operador binario devem ser do tipo int",
                             detalhe);
                no->tipo = TipoErro;
                return TipoErro;
            }

            switch (no->op) {
                case OP_MAIS:
                case OP_MENOS:
                case OP_VEZES:
                case OP_DIVISAO:
                    no->tipo = TipoInt;
                    break;

                case OP_MENOR:
                case OP_MENOR_IGUAL:
                case OP_MAIOR:
                case OP_MAIOR_IGUAL:
                case OP_IGUAL:
                case OP_DIFERENTE:
                    no->tipo = TipoBool;
                    break;
            }
            return no->tipo;
        }

        case NO_CHAMADA: {
            Simbolo *s = buscarSimbolo(no->nome);
            if (s == NULL) {
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Funcao nao declarada", no->nome);
                for (NoAST *arg = no->filho[0]; arg != NULL; arg = arg->irmao) {
                    analisarExpressao(arg);
                }
                no->tipo = TipoErro;
                return TipoErro;
            }

            if (s->categoria != CAT_FUNCAO) {
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Identificador nao e uma funcao", no->nome);
                for (NoAST *arg = no->filho[0]; arg != NULL; arg = arg->irmao) {
                    analisarExpressao(arg);
                }
                no->tipo = TipoErro;
                return TipoErro;
            }

            no->simbolo = s;

            int idx = 0;
            bool erroArgs = false;

            for (NoAST *arg = no->filho[0]; arg != NULL; arg = arg->irmao) {
                TipoDado tArg = analisarExpressao(arg);

                if (idx < s->qtdParams) {
                    if (tArg != TipoErro && tArg != s->tiposParams[idx]) {
                        char detalhe[128];
                        snprintf(detalhe, sizeof(detalhe),
                                 "funcao '%s', argumento %d: esperado %s, recebido %s",
                                 no->nome, idx + 1,
                                 nomeTipo(s->tiposParams[idx]), nomeTipo(tArg));
                        reportarErro(FASE_SEMANTICA, arg->linha,
                                     "Tipo de argumento incompativel na chamada de funcao",
                                     detalhe);
                        erroArgs = true;
                    } else if (tArg == TipoErro) {
                        erroArgs = true;
                    }
                }
                idx++;
            }

            if (idx != s->qtdParams) {
                char detalhe[128];
                snprintf(detalhe, sizeof(detalhe),
                         "funcao '%s': esperado %d argumento(s), recebido %d",
                         no->nome, s->qtdParams, idx);
                reportarErro(FASE_SEMANTICA, no->linha,
                             "Numero incorreto de argumentos na chamada de funcao",
                             detalhe);
                erroArgs = true;
            }

            no->tipo = erroArgs ? TipoErro : s->tipoRetorno;
            return no->tipo;
        }

        default:
            return TipoErro;
    }
}

static void verificarFuncaoMain(NoAST *raiz) {
    Simbolo *sMain = buscarSimbolo("main");
    if (sMain == NULL || sMain->categoria != CAT_FUNCAO) {
        reportarErro(FASE_SEMANTICA, 0, "Funcao 'main' nao declarada", NULL);
        return;
    }

    if (sMain->tipoRetorno != TipoVoid) {
        reportarErro(FASE_SEMANTICA, sMain->linhaDeclaracao,
                     "Funcao 'main' deve ter retorno void em C-Minus", "main");
    }

    if (sMain->qtdParams != 0) {
        reportarErro(FASE_SEMANTICA, sMain->linhaDeclaracao,
                     "Funcao 'main' nao deve receber parametros", "main");
    }

    NoAST *ultima = raiz;
    while (ultima != NULL && ultima->irmao != NULL) {
        ultima = ultima->irmao;
    }
    if (ultima == NULL || ultima->kind != NO_DECL_FUNC || strcmp(ultima->nome, "main") != 0) {
        reportarErro(FASE_SEMANTICA, sMain->linhaDeclaracao,
                     "Funcao 'main' deve ser a ultima declaracao do programa", "main");
    }
}

void analisarSemantica(NoAST *raiz) {
    inicializarTabelaSimbolos();
    registrarFuncoesPreDefinidas();

    for (NoAST *decl = raiz; decl != NULL; decl = decl->irmao) {
        if (decl->kind == NO_DECL_VAR) {
            analisarDeclaracaoVar(decl);
        } else if (decl->kind == NO_DECL_FUNC) {
            analisarDeclaracaoFunc(decl);
        }
    }

    verificarFuncaoMain(raiz);
}