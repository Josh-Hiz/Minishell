/**
 * Name: Joshua Hizgiaev
 * Date: 03/18/2024
 * Pledge: I pledge my honor that I have abided by the Stevens Honor System.
 * Assignment: minishell.c
 * Description: C program to "simulate" a shell 
**/

#define BLUE "\x1b[34;1m"
#define DEFAULT "\x1b[0m"
#define MAX_COMMAND_LEN 4096

#include <stdio.h> // standard io
#include <stdlib.h> // standard library
#include <unistd.h> // standard symbolic constants and types
#include <errno.h> // system error numbers
#include <dirent.h> // directory entry types
#include <pwd.h> // password struct
#include <ctype.h> // character types
#include <string.h> // string operations
#include <signal.h>
#include <sys/wait.h> // declarations for waiting
#include <sys/types.h> // data types for pid and gid
#include <sys/stat.h> // data returned by the stat() function
#include <linux/limits.h> // get PATH_MAX

volatile sig_atomic_t interrupted;

// shell struct to store the cwd to make it easier to get the cwd
typedef struct Shell {
    char* cwd;
} shell;

// struct to hold info about process so we can qsort on them
typedef struct Process {
    int pid;
    char* owner;
    char* command;
} process;

// vector is basically a dynamically size array so we can add proccess
// and qsort on the array its based on
typedef struct Vector {
    process** arr;
    size_t size;
    size_t cap; 
} vector;

// function to dynamically create a process
process* createProcess(int pid, char* owner, char* command){
    process* new_proc = (process*)malloc(sizeof(process));
    if(new_proc == NULL){
        return NULL;
    }
    new_proc->pid = pid;
    new_proc->owner = owner;
    if(command == NULL){
        new_proc->command = ""; // No malloc needed
    } else {
        new_proc->command = command;
    }
    return new_proc;
}

// Create a new vector object and init fields
vector* init_vector(size_t cap){
    vector* vp = (vector*)malloc(sizeof(vector));
    if(vp == NULL){
        return NULL;
    }
    vp->arr = (process**)malloc(cap * sizeof(process*));
    if(vp->arr==NULL){
        free(vp);
        return NULL;
    }
    vp->size = 0;
    vp->cap = cap;
    return vp;
}

// frees all elements within the array, however if the command 
// is an empty string or NULL (meaning fgets return NULL when reading)
// then no need to free it as empty strings wont be dynamically allocated
void destroy_vector(vector* vp){
    for(size_t i = 0; i < vp->size; i++){
        free(vp->arr[i]->owner);
        if(vp->arr[i]->command!=NULL && strcmp(vp->arr[i]->command,"")!=0){
            free(vp->arr[i]->command);
        }
        free(vp->arr[i]);
    }
    free(vp->arr);
    free(vp);
}

// will add an element to a vector, if the size reaches the capacity
// use realloc to increase the space of the vector
void vec_add(vector* vp, process* proc){
    if(vp->size == vp->cap){
        vp->cap*=2;
        vp->arr = realloc(vp->arr,vp->cap*sizeof(process*));
    }
    vp->arr[vp->size++] = proc;
}

// given a directory entry, loop their d_name to make sure its 
// a number to know if its a pid
int is_pid_dir(const struct dirent* entry){
    const char* p;
    for(p=entry->d_name; *p; p++){
        if(!isdigit(*p)){
            return 0;
        }
    }
    return 1;
}

// function to use for qsort to compare pids
int compare_pids(const void* a, const void* b){
    const process* proc_a = *((process**)a);
    const process* proc_b = *((process**)b);
    return proc_a->pid - proc_b->pid;
}

// function to perform qsort on a vector based on pids
void sort_vec(vector* vp){
    qsort(vp->arr,vp->size,sizeof(process*),compare_pids);
}

// my own implementation of strdup to use for lp to make duplicates
char* strdup(const char* str) {
    int n = strlen(str)+1; 
    char* dup = malloc(n);
    if(dup == NULL){
        fprintf(stderr,"Error: malloc() failed. %s.\n",strerror(errno));
        return ""; // return an empty string so it can still be printed
    }
    if(dup){
        strcpy(dup,str);
    }
    return dup;
}

// lp command that will list the pid, owner, and process name for 
// all procs in /proc, if the process name cant be read it will simply
// be blank
void lp(){
    vector* vp = init_vector(100);
    if(vp == NULL){
        fprintf(stderr, "Error: malloc() failed. %s.\n",strerror(errno));
        return;
    }
    char path[5+256+8];
    char stat_path[5+256];
    char cmdline[PATH_MAX]; 
    DIR* dp;
    struct dirent* dirp;
    struct stat sb;
    int read_flag = 0;
    dp = opendir("/proc");
    if(dp == NULL){
        fprintf(stderr,"Error: Cannot enter /proc/ directory in lp. %s.\n",strerror(errno));
        destroy_vector(vp);
        return;
    }
    while((dirp = readdir(dp))!=NULL){
        if(strcmp(dirp->d_name,".")==0||strcmp(dirp->d_name,"..")==0||!is_pid_dir(dirp)) continue;
        snprintf(path,sizeof(path)+1,"/proc/%s/cmdline",dirp->d_name);
        FILE* fp_cmdline = fopen(path,"r");
        if(!fp_cmdline){
            fprintf(stderr,"Error: fopen() failed. %s.\n",strerror(errno));
            continue;
        }
        int pid = atoi(dirp->d_name);
        if(fgets(cmdline, sizeof(cmdline),fp_cmdline)==NULL){
            // Got a null cmd line so we can just print the first two things
            read_flag=1; 
        }
        if(read_flag == 0) cmdline[strcspn(cmdline,"\n")]='\0';
        fclose(fp_cmdline);
        snprintf(stat_path,sizeof(stat_path)+1,"/proc/%s",dirp->d_name);
        if(stat(stat_path,&sb)==-1){
            fprintf(stderr,"Error: stat() failed. %s.\n",strerror(errno));
            continue;
        }
        struct passwd* pw = getpwuid(sb.st_uid);
        if(pw == NULL){
            fprintf(stderr,"Error: Cannot get passwd entry. %s.\n",strerror(errno));
            continue;
        }
        char* owner = pw->pw_name;
        process* new_proc;
        if(read_flag == 1){
            new_proc = createProcess(pid,strdup(owner),NULL);
        } else {
            new_proc = createProcess(pid,strdup(owner),strdup(cmdline));
        }
        if(new_proc == NULL){
            fprintf(stderr,"Error: malloc() failed. %s.\n",strerror(errno));
            continue;
        }
        vec_add(vp,new_proc);
        read_flag = 0;
    }
    closedir(dp);
    sort_vec(vp);
    for(size_t i = 0; i < vp->size; i++){
        printf("%d %s %s\n",vp->arr[i]->pid,vp->arr[i]->owner,vp->arr[i]->command);
    }
    destroy_vector(vp);
}

// init a new shell object with malloc
shell* init_shell(char* cwd){
    shell* sh = (shell*)malloc(sizeof(shell));
    if(sh == NULL){
        return NULL;
    }
    sh->cwd = cwd;
    return sh; 
}

// exit the shell with exit success a free memory
void exit_shell(shell* sh){
    free(sh->cwd);
    free(sh);
    exit(EXIT_SUCCESS);
}

// simple way to set the cwd of the shell
void set_cwd(shell* sh){
    free(sh->cwd);
    sh->cwd = getcwd(NULL,0);
    return; 
}

// trim leading whitespace so its less annoying to test
void trim_whitespace(char* str){
    int n = strlen(str);
    while(n>0 && isspace((unsigned char)str[n-1])){
        str[n-1]='\0';
        n--;
    }
}

// cd command
void cd(shell* sh, char* path){
    // Handle cd and cd ~
    if(path==NULL||strcmp(path,"~")==0){
        struct passwd* pw = getpwuid(getuid());
        if(pw==NULL){
            fprintf(stderr,"Error: Cannot get passwd entry. %s.\n",strerror(errno));
            return; 
        } else if(chdir(pw->pw_dir)==-1){
            fprintf(stderr,"Error: Cannot change directory to %s. %s.\n",pw->pw_dir,strerror(errno));
            return;
        } else {
            set_cwd(sh);
        }
    } else if(path[0]=='~') { // perform tilda expansion
        struct passwd* pw = getpwuid(getuid());
        if(pw == NULL){
            fprintf(stderr,"Error: Cannot get passwd entry. %s.\n",strerror(errno));
            return;
        }
        size_t home_dir_len = strlen(pw->pw_dir);
        size_t path_len = strlen(path);
        char* new_path = (char*)malloc(home_dir_len+path_len);
        if(new_path == NULL){
            fprintf(stderr,"Error: malloc() failed. %s.\n",strerror(errno));
            return;
        }
        strcpy(new_path,pw->pw_dir);
        strcat(new_path,path+1);
        if(chdir(new_path)==-1){
            fprintf(stderr,"Error: Cannot change directory to %s. %s.\n",path,strerror(errno));
            free(new_path);
            return;
        }
        free(new_path);
        set_cwd(sh);
    } else {
        if(chdir(path)==-1){
            fprintf(stderr,"Error: Cannot change directory to %s. %s.\n",path,strerror(errno));
            return;
        }
        set_cwd(sh);
    }
}

// lf command
void lf(shell* sh){
    DIR* dp;
    struct dirent* dirp;
    dp = opendir(sh->cwd);
    if(dp==NULL){
        fprintf(stderr,"Error: Cannot enter current directory in lf. %s.\n",strerror(errno));
        return; 
    }
    while((dirp=readdir(dp))!=NULL){
        if(strcmp(dirp->d_name,".")==0 || strcmp(dirp->d_name,"..")==0){continue;}
        printf("%s\n",dirp->d_name);
    }
    closedir(dp);
}

void minishell_handler(int sig){
    if(sig==SIGINT){
        interrupted = 1;
    }
}

int main(){
    char* cwd = getcwd(NULL,0);
    if(cwd == NULL){
        fprintf(stderr,"Error: Cannot get current working directory. %s.\n",strerror(errno));
        exit(EXIT_FAILURE); 
    }
    
    shell* sh = init_shell(cwd);
    if(sh == NULL){
        free(cwd);
        fprintf(stderr,"Error: malloc() failed. %s.\n",strerror(errno));
        exit(EXIT_FAILURE);
    }
    
    struct sigaction action = {.sa_mask=0,.sa_flags=0,.sa_handler=minishell_handler};
    if(sigaction(SIGINT, &action, NULL) < 0){
        fprintf(stderr,"Error: Canot register signal handler. %s.\n",strerror(errno));
        exit(EXIT_FAILURE);
    }
    
    char input[MAX_COMMAND_LEN];
    char** argv; 

    while(1){
        interrupted = 0;
        printf("%s[%s]%s> ",BLUE,sh->cwd,DEFAULT);
        if(fgets(input,sizeof(input),stdin)==NULL){
            if(interrupted == 1){
                printf("\n");
                continue;
            } else {
                fprintf(stderr,"Error: Failed to read from stdin. %s.\n",strerror(errno));
                continue;
            }
        }
        trim_whitespace(input); 
        int num_args = 1;
        char* ptr = input;
        while((ptr = strchr(ptr, ' '))!=NULL){
            num_args++;
            ptr++;
        }
        
        argv = (char**)malloc(num_args * sizeof(char*));
        if(argv == NULL){
            fprintf(stderr, "Error: malloc() failed. %s.\n",strerror(errno));
            continue;
        }

        char* token = strtok(input, " ");
        
        if(token == NULL){
            free(argv);
            continue;
        }

        int idx = 0;
        while(token!=NULL){
            argv[idx] = token; 
            token = strtok(NULL, " ");
            idx++;
        }

        char* command = argv[0];
        if(strcmp(command,"exit")==0){
            if(num_args > 1){
                fprintf(stderr,"Error: Too many arguments to exit.\n");
                free(argv);
                continue;
            }
            free(argv);
            exit_shell(sh);
        } else if(strcmp(command,"cd")==0){
            if(num_args > 2){
                fprintf(stderr,"Error: Too many arguments to cd.\n");
                free(argv);
                continue;
            } else if(num_args == 1){
                cd(sh,NULL);
                free(argv);
            } else {
                cd(sh,argv[1]);
                free(argv); 
            }
        } else if(strcmp(command,"lf")==0){
            if(num_args > 1){
                fprintf(stderr,"Error: Too many arguments to lf.\n");
                free(argv);
                continue;
            }
            lf(sh);
            free(argv); 
        } else if(strcmp(command,"pwd")==0){
            if(num_args > 1){
                fprintf(stderr,"Error: Too many arguments to pwd.\n");
                free(argv);
                continue;
            }
            char* pwd = getcwd(NULL,0);
            if(pwd==NULL){
                fprintf(stderr,"Error: Cannot get current working directory. %s.\n",strerror(errno));
                free(argv);
                continue; 
            }
            printf("%s\n",pwd);
            free(pwd);
            free(argv);
        } else if(strcmp(command,"lp")==0){
            if(num_args > 1){
                fprintf(stderr,"Error: Too many arguments to lp.\n");
                free(argv);
                continue;
            }
            lp(); 
            free(argv); 
        } else {
            // run exec
            argv = realloc(argv,(num_args+1)*sizeof(char*));
            if(argv == NULL){
                fprintf(stderr,"Error: realloc() failed. %s.\n",strerror(errno));
                free(argv);
                continue;
            }
            argv[num_args]=NULL;
            pid_t p = fork();
            if(p < 0){
                fprintf(stderr,"Error: fork() failed. %s.\n",strerror(errno));
                free(argv);
                continue;
            } else if(p==0){
                execvp(command,argv);
                fprintf(stderr,"Error: exec() failed. %s.\n",strerror(errno));
                free(argv);
                exit_shell(sh);
            } else {
                free(argv);
                int status;
                pid_t pid=0;
                // Since I am using waitpid here I do not need to error check wait(), rather I error check waitpid() and put its appropriate fprintf
                while((pid = waitpid(p,&status,0)!=p)){
                    if(pid == -1) {
                        fprintf(stderr,"Error: waitpid() failed. %s.\n",strerror(errno));
                        continue;
                    }
                }
            }
        }
        if(interrupted == 1){
            printf("\n");
        }
    }
}
