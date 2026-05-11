#include "incrocio.h"
#include "specifiche.h"
#include <errno.h>
#include <fcntl.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define N_MACCHINE 4

int pid_garage;
sem_t* sem_cross_car[4];  // semafori usati tra l'incrocio e macchine.
sem_t* ready;  // semaforo usato delle macchine per avvisare l'incorcio che hanno attraversato.
volatile sig_atomic_t terminate = 0;  // variabile che viene incrementata alla ricezione di SIGTERM

// funzione che pulisce i semafori se li trova. in modo tale da aprire correttamente i semafori con i valori giusti.
void sem_cleanup() {
    char* sem_names[] = { "/cross_car0", "/cross_car1", "/cross_car2", "/cross_car3", "/ready" };
    for (int i = 0; i < 5; i++) {
        if (sem_unlink(sem_names[i]) == -1 && errno != ENOENT) {
            perror("errore nell'unlink dei semafori\n");
            exit(EXIT_FAILURE);
        }
    }
}

// gestore di SIGTERM per l'incrocio.
void SigTermHandlerCross(int signum) {
    terminate = 1;
    kill(pid_garage, SIGTERM);
}

// Gestore del SIGTERM per il garage
void SigTermHandlerGarage(int signum) { terminate = 1; }

int main(int argc, char* argv[]) {
    int iRet = EXIT_SUCCESS;

    // creazione delle pipe
    int incrocio_garage[2];  // pipe per la comunicazione tra l'incrocio e il garage
    if (pipe(incrocio_garage) == -1) {
        perror("erorre in pipe\n");
        return EXIT_FAILURE;
    }

    // Gestione di SIGINT da parte di tutti i processi (viene ignorato).
    struct sigaction sa;
    sa.sa_handler = SIG_IGN;
    if (sigemptyset(&sa.sa_mask) == -1) {
        perror("errore in sigemptyset\n");
        return EXIT_FAILURE;
    }
    sa.sa_flags = SA_RESTART;
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("errore in sigaction\n");
        return EXIT_FAILURE;
    }

    // crezione e apertura dei semafori. Cancello i semafori (se ci sono) e poi li apro.
    sem_cleanup();
    sem_cross_car[0] = sem_open("/cross_car0", O_CREAT | O_EXCL, 0644, 0);
    sem_cross_car[1] = sem_open("/cross_car1", O_CREAT | O_EXCL, 0644, 0);
    sem_cross_car[2] = sem_open("/cross_car2", O_CREAT | O_EXCL, 0644, 0);
    sem_cross_car[3] = sem_open("/cross_car3", O_CREAT | O_EXCL, 0644, 0);

    //  gestisco eventuali errori in apertura dei semafori.
    for (int i = 0; i < N_MACCHINE; i++) {
        if (sem_cross_car[i] == SEM_FAILED) {
            perror("errore nell'apertura del semaforo\n");
            return EXIT_FAILURE;
        }
    }
    if ((ready = sem_open("/ready", O_CREAT | O_EXCL, 0644, 0)) == SEM_FAILED) {
        perror("errore nell'apertura del semaforo\n");
        return EXIT_FAILURE;
    }

    pid_garage = fork();  // creazione del processo garage
    if (pid_garage == -1) {
        perror("errore in fork\n");
        return EXIT_FAILURE;
    } else if (pid_garage == 0) {  // parte del garage, in cui creo le 4 macchine
        int pid_automobile[N_MACCHINE];  // variabile in cui salviamo il pid delle macchine create.
        automobile* AM;  // struttura che simula le caratteristiche della macchina: numero della macchina e strada in cui dovrà svoltare.
        int indice_macchina = -1;  // indice con cui riconoscere una macchina dall'altra, settata a -1 per distinguere le macchine dall'incrocio.
        int pid_incrocio = getppid();

        // Gestione di SIGTERM per il garage
        struct sigaction strG;
        memset(&strG, '\0', sizeof(strG));
        strG.sa_handler = SigTermHandlerGarage;
        strG.sa_flags = SA_RESTART;
        if (sigaction(SIGTERM, &strG, NULL) == -1) {
            perror("errore in sigaction all'interno del garage\n");
            kill(getppid(), SIGTERM);
            return EXIT_FAILURE;
        }

        int file = open("macchine.txt", O_CREAT | O_WRONLY | O_TRUNC, S_IRUSR | S_IWUSR);  // apertura del file macchine.txt
        if (file == -1) {
            perror("errore in open all'interno del garage\n");
            kill(getppid(), SIGTERM);
            return EXIT_FAILURE;
        }
        if (close(incrocio_garage[0]) == -1) {  // chiusura della pipe in lettura.
            perror("errore in close all'interno del garage\n");
            kill(getppid(), SIGTERM);
            return EXIT_FAILURE;
        }
        while (!terminate) {
            int direzione[N_MACCHINE];
            for (int i = 0; i < N_MACCHINE; i++) {
                direzione[i] = EstraiDirezione(i);  // Estraggo la direzione in cui la macchina deve andare.
                pid_automobile[i] = fork();  // Creazione del processo macchina.
                if (pid_automobile[i] == -1) {
                    if (i == 0) {
                        perror("errore nella creazione delle macchine\n");
                        write(incrocio_garage[1], "n", 1);
                        close(file);
                        close(incrocio_garage[1]);
                        return EXIT_FAILURE;
                    } else {
                        perror("errore nella creazione delle macchine\n");
                        write(incrocio_garage[1], "n", 1);
                        close(file);
                        close(incrocio_garage[1]);
                        for (int p = 0; p < i; p++) {
                            kill(pid_automobile[p], SIGQUIT);
                            waitpid(pid_automobile[p], NULL, 0);
                        }
                    }
                } else if (pid_automobile[i] == 0) {  // creazione della struttura macchina.
                    indice_macchina = i;
                    AM = malloc(sizeof(automobile));
                    AM->n_macchina = i;
                    AM->n_strada = i;
                    AM->direzione = direzione[i];

                    // ignoro SIGTERM all'interno delle macchine
                    struct sigaction stint;
                    stint.sa_handler = SIG_IGN;
                    if (sigemptyset(&stint.sa_mask) == -1) {
                        perror("errore in sigemptyset\n");
                        return EXIT_FAILURE;
                    }
                    stint.sa_flags = SA_RESTART;
                    if (sigaction(SIGTERM, &stint, NULL) == -1) {
                        perror("errore in sigaction\n");
                        return EXIT_FAILURE;
                    }

                    break;
                }
            }
            if (indice_macchina != -1) {
                // parte delle automobili
                dup2(file, STDOUT_FILENO);
                if (sem_wait(sem_cross_car[AM->n_macchina]) == -1) {  // aspetto che venga data il permesso alla macchina di passare.
                    perror("errore in sem_wait nel processo macchina\n");
                    kill(pid_incrocio, SIGTERM);
                    exit(EXIT_FAILURE);
                }
                printf("%d\n", AM->direzione);
                fflush(stdout);
                if (sem_post(ready) == -1) {  // informo l'incrocio il passaggio della macchina.
                    perror("errore in sem_post nel processo macchina\n");
                    kill(getpid(), SIGTERM);
                    exit(EXIT_FAILURE);
                }
                close(file);
                sem_close(sem_cross_car[AM->n_macchina]);
                sem_close(ready);
                free(AM);
                return iRet;
            } else {
                // parte del garage
                for (int i = 0; i < 4; i++) {  // invio del messaggio a video delle macchine e della loro direzione
                    printf("la macchina %d deve svoltare verso la strada numero %d\n", i, direzione[i]);
                }
                write(incrocio_garage[1], "r", 1);  // informo l'incrocio che le macchine sono state create

                write(incrocio_garage[1], direzione, sizeof(direzione));  // mando all'incrocio l'array contentente la direzione in cui svolteranno le macchine
                for (int i = 0; i < N_MACCHINE; i++) {
                    waitpid(pid_automobile[i], NULL, 0);
                }
                sleep(1);
            }
        }
        for (int i = 0; i < N_MACCHINE; i++) {
            sem_close(sem_cross_car[i]);
        }
        sem_close(ready);
        close(file);
        close(incrocio_garage[1]);
        return iRet;
    } else {  // parte dell'incrocio
        close(incrocio_garage[1]);
        int ordine[4];
        int Buff2[4];

        // gestione di SIGTERM dell'incrocio
        struct sigaction strC;
        memset(&strC, '\0', sizeof(strC));
        strC.sa_handler = SigTermHandlerCross;
        strC.sa_flags = SA_RESTART;
        if (sigaction(SIGTERM, &strC, NULL) == -1) {
            perror("errore in sigaction all'interno dell'incrocio\n");
            kill(pid_garage, SIGTERM);
            wait(NULL);
            return EXIT_FAILURE;
        }

        char Buff[2];
        int res;
        char end = '\n';
        int fd = open("incrocio.txt", O_CREAT | O_WRONLY | O_TRUNC, S_IRUSR | S_IWUSR);
        if (fd == -1) {
            perror("errore in open all'interno dell'incrocio\n");
            kill(getpid(), SIGTERM);
            wait(NULL);
        }

        while (((res = read(incrocio_garage[0], Buff, 1)) > 0) && !terminate) {
            if (Buff[0] == 'r') {  // L'incrocio riceve il messaggio che le macchine sono state create correttamente 'r' e procede a farle passare
                res = read(incrocio_garage[0], &Buff2, sizeof(Buff2));  // Mi faccio inviare il vettore contenente la direzione che le macchine devono prendere.
                while (res == -1 && errno == EINTR) {  // Se dovesse arrivare un segnale mentre sto su una read bloccante rifaccio la read
                    res = read(incrocio_garage[0], &Buff2, sizeof(Buff2));
                }
                for (int i = 0; i < 4; i++) {  // Estraggo la prossima macchina da far passare metto verde il semaforo corrispondente
                    ordine[i] = GetNextCar(Buff2);  // estraggo il numero della macchina che dovrà passare seguendo le regole stradali.
                    if (sem_post(sem_cross_car[ordine[i]]) == -1) {  // Permetto al processo macchina di passare.
                        perror("erorre in sem_post all'interno dell'incrocio\n");
                        kill(getpid(), SIGTERM);
                        wait(NULL);
                    }
                    char num = Buff2[ordine[i]] + '0';  // converto l'intero in carattere
                    write(fd, &num, 1);
                    write(fd, &end, 1);  // scrivo sul file il numero della strada e carattere endline
                    printf("La macchina numero %d procede verso la strada numero %d\n", ordine[i], Buff2[ordine[i]]);
                    fflush(stdout);
                    if (sem_wait(ready) == -1) {  // Aspetto che il processo macchina abbia attraversato.
                        perror("errore in sem_wait all'interno dell'incrocio\n");
                        kill(getpid(), SIGTERM);
                        wait(NULL);
                    }
                    Buff2[ordine[i]] = -1;  // segnalo che la macchina è passata impostando il valore a -1
                }
            } else {  // riceviamo un messaggio diverso da quello che ci aspettavamo dovuto ad un error in fork().
                break;
            }
        }
        // chiusura dei semafori.
        sem_close(ready);
        for (int i = 0; i < N_MACCHINE; i++) {
            sem_close(sem_cross_car[i]);
        }
        close(fd);
    }
    waitpid(pid_garage, NULL, 0);
    close(incrocio_garage[0]);
    sem_cleanup();

    return iRet;
}
