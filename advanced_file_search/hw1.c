#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#include <ctype.h>
#include <signal.h>
#include <stdbool.h>

// Global bayraklar ve kriterler
volatile sig_atomic_t keep_running = 1;
bool global_found = false;

// Kriter yapýlandýrmasý
typedef struct {
    char *filenameRegexp;
    int fileSize;
    char *fileType;
    char *permissions;
    int numLinks;
} SearchCriteria;

// Aðaç düðümü takibi için yapý
typedef struct {
    char name[256];
    bool printed;
} PathNode;

PathNode path_stack[1024]; // Maksimum dizin derinliði varsayýmý

// Fonksiyon prototipleri
void handle_sigint(int sig);
bool match_pattern(const char *name, const char *pattern);
void get_permissions_string(mode_t mode, char *str);
void print_tree_branch(int depth);
bool check_criteria(const char *name, struct stat *st, SearchCriteria *criteria);
void searchRecursive(const char *basePath, const char *name, int depth, SearchCriteria *criteria);

// Sinyal yakalayýcý
void handle_sigint(int sig) {
	(void)sig;
    const char msg[] = "\nTerminating gracefully... Cleaning up resources.\n";
    write(STDERR_FILENO, msg, sizeof(msg) - 1);
    keep_running = 0;
}

// Case-insensitive + regexp eþleþmesi
bool match_pattern(const char *name, const char *pattern) {
    if (*pattern == '\0') return *name == '\0';

    if (*(pattern + 1) == '+') {
        char target = tolower(*pattern);
        if (tolower(*name) != target) return false;
        
        // '+' operatörü: bir veya daha fazla tekrar
        while (*name != '\0' && tolower(*name) == target) {
            if (match_pattern(name + 1, pattern + 2)) return true;
            name++;
        }
        return false;
    }

    if (*name != '\0' && tolower(*name) == tolower(*pattern)) {
        return match_pattern(name + 1, pattern + 1);
    }
    return false;
}

void get_permissions_string(mode_t mode, char *str) {
    str[0] = (mode & S_IRUSR) ? 'r' : '-';
    str[1] = (mode & S_IWUSR) ? 'w' : '-';
    str[2] = (mode & S_IXUSR) ? 'x' : '-';
    str[3] = (mode & S_IRGRP) ? 'r' : '-';
    str[4] = (mode & S_IWGRP) ? 'w' : '-';
    str[5] = (mode & S_IXGRP) ? 'x' : '-';
    str[6] = (mode & S_IROTH) ? 'r' : '-';
    str[7] = (mode & S_IWOTH) ? 'w' : '-';
    str[8] = (mode & S_IXOTH) ? 'x' : '-';
    str[9] = '\0';
}

// Eþleþen dosyaya kadar olan aðaç dalýný yazdýr
void print_tree_branch(int depth) {
    for (int i = 0; i <= depth; i++) {
        if (!path_stack[i].printed) {
            for (int j = 0; j < i; j++) {
                printf(j == i - 1 ? "|-- " : "    "); 
            }
            printf("%s\n", path_stack[i].name);
            path_stack[i].printed = true; // Sadece bir kere yazdýrýlmasý için iþaretle
        }
    }
}

// Tüm kriterleri tek bir yerde kontrol eden fonksiyon
bool check_criteria(const char *name, struct stat *st, SearchCriteria *criteria) {
    if (criteria->fileSize != -1 && st->st_size != criteria->fileSize) return false; 
    if (criteria->numLinks != -1 && (int)st->st_nlink != criteria->numLinks) return false; 
    
    if (criteria->fileType != NULL) {
        char t = criteria->fileType[0];
        if ((t == 'd' && !S_ISDIR(st->st_mode)) || (t == 'f' && !S_ISREG(st->st_mode)) ||
            (t == 'l' && !S_ISLNK(st->st_mode)) || (t == 'b' && !S_ISBLK(st->st_mode)) ||
            (t == 'c' && !S_ISCHR(st->st_mode)) || (t == 'p' && !S_ISFIFO(st->st_mode)) ||
            (t == 's' && !S_ISSOCK(st->st_mode))) return false; 
    }

    if (criteria->permissions != NULL) {
        char pStr[10];
        get_permissions_string(st->st_mode, pStr);
        if (strcmp(pStr, criteria->permissions) != 0) return false; 
    }

    if (criteria->filenameRegexp != NULL) {
        if (!match_pattern(name, criteria->filenameRegexp)) return false; 
    }

    return true;
}

void searchRecursive(const char *basePath, const char *name, int depth, SearchCriteria *criteria) {
    if (!keep_running) return;

    char fullPath[2048];
    if (depth == 0) {
        strncpy(fullPath, basePath, sizeof(fullPath) - 1);
    } else {
        snprintf(fullPath, sizeof(fullPath), "%s/%s", basePath, name);
    }
    fullPath[sizeof(fullPath)-1] = '\0';

    struct stat st;
    // stat yerine lstat kullanarak sembolik linkleri (-t l) yakalayabiliyoruz
    if (lstat(fullPath, &st) == -1) {
        fprintf(stderr, "Error lstat: %s\n", fullPath); 
        return;
    }

    // Bulunduðumuz konumu yýðýna ekle (henüz ekrana yazdýrýlmadý)
    strncpy(path_stack[depth].name, name, sizeof(path_stack[depth].name) - 1);
    path_stack[depth].name[sizeof(path_stack[depth].name)-1] = '\0';
    path_stack[depth].printed = false;

    // Kriter kontrolü - ana dizini (depth 0) de kontrol ediyor
    if (check_criteria(name, &st, criteria)) {
        print_tree_branch(depth);
        global_found = true;
    }

    // Eðer bu bir klasörse içindekileri tara
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(fullPath);
        if (!dir) {
            fprintf(stderr, "Error opening directory %s: %s\n", fullPath, strerror(errno)); 
            return;
        }

        struct dirent *entry;
        while (keep_running && (entry = readdir(dir)) != NULL) {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
                continue;

            searchRecursive(fullPath, entry->d_name, depth + 1, criteria); 
        }
        closedir(dir);
    }
}

int main(int argc, char *argv[]) {
    // Sinyal yönetimi baþlatýlýyor
    struct sigaction sa = {.sa_handler = handle_sigint, .sa_flags = 0};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL); 

    SearchCriteria criteria = {NULL, -1, NULL, NULL, -1};
    char *targetDir = NULL;
    int opt;

    // Argümanlarý al [cite: 19, 20, 21]
    while ((opt = getopt(argc, argv, "w:f:b:t:p:l:")) != -1) {
        switch (opt) {
            case 'w': targetDir = optarg; break; 
            case 'f': criteria.filenameRegexp = optarg; break; 
            case 'b': criteria.fileSize = atoi(optarg); break; 
            case 't': criteria.fileType = optarg; break; 
            case 'p': criteria.permissions = optarg; break; 
            case 'l': criteria.numLinks = atoi(optarg); break; 
            default: fprintf(stderr, "Usage: %s -w path [-f pattern] [-b size] ...\n", argv[0]); exit(1);
        }
    }

    // Gerekli parametrelerin kontrolü [cite: 7, 19, 47]
    if (!targetDir || (criteria.filenameRegexp == NULL && criteria.fileSize == -1 && 
        criteria.fileType == NULL && criteria.permissions == NULL && criteria.numLinks == -1)) {
        fprintf(stderr, "Usage: %s -w path [-f pattern] [-b size] [-t type] [-p permissions] [-l links]\n", argv[0]); 
        exit(EXIT_FAILURE);
    }

    // Aðaç taramasýný ana dizinden baþlat
    searchRecursive(targetDir, targetDir, 0, &criteria);

    // Kriterleri saðlayan hiçbir dosya bulunamadýysa [cite: 34]
    if (!global_found) printf("No file found\n"); 

    return 0;
}
