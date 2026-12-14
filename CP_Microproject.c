#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FILE_NAME "Library.bin"
#define INVENTORY_FILE "Inventory.bin"
#define ISSUES_FILE "Issues.bin"
#define CRED_LEN 20
#define NAME_LEN 50

typedef struct { int dd, mm, yyyy; } Date;
typedef struct { char user[CRED_LEN], pass[CRED_LEN]; } Header;
typedef struct {
    int id;
    char book[NAME_LEN], author[NAME_LEN];
    int totalCopies;
} InventoryBook;
typedef struct {
    int id;
    char student[NAME_LEN];
    Date issue;
} Issue;
typedef struct {
    int id;
    char book[NAME_LEN], author[NAME_LEN], student[NAME_LEN];
    Date issue;
} LegacyBook;

/* ---------- Input & Utility Helpers ---------- */

static int readLine(char *buf, size_t size) {
    if (size == 0 || size > (size_t)INT_MAX || !fgets(buf, (int)size, stdin)) return 0;
    size_t len = strcspn(buf, "\n");
    if (buf[len] == '\n') {
        buf[len] = '\0';
    } else {
        int ch = getchar();
        if (ch != '\n' && ch != EOF) {
            while ((ch = getchar()) != '\n' && ch != EOF) {}
            buf[0] = '\0';
            printf("Input too long. Try again.\n");
            return 1;
        }
    }
    len = strcspn(buf, "\r");
    buf[len] = '\0';
    return 1;
}

static int readInt(int *val) {
    char line[64], *end;
    if (!readLine(line, sizeof(line))) return 0;

    char *start = line;
    while (isspace((unsigned char)*start)) start++;
    if (!*start) return 0;

    errno = 0;
    long parsed = strtol(start, &end, 10);
    if (start == end || errno == ERANGE || parsed < INT_MIN || parsed > INT_MAX)
        return 0;
    while (isspace((unsigned char)*end)) end++;
    if (*end) return 0;

    *val = (int)parsed;
    return 1;
}

static void pauseScreen(void) {
    char tmp[8];
    printf("\nPress Enter to continue...");
    readLine(tmp, sizeof(tmp));
}

static void printHeader(const char *title) {
    printf("\n==================================================\n");
    printf("            LIBRARY MANAGEMENT SYSTEM             \n");
    printf("--------------------------------------------------\n");
    printf("  %s\n", title);
    printf("==================================================\n");
}

static FILE *openFile(const char *path, const char *mode) {
    FILE *fp = fopen(path, mode);
    if (!fp) {
        perror(path);
        exit(EXIT_FAILURE);
    }
    return fp;
}

static FILE *openDB(const char *mode) {
    return openFile(FILE_NAME, mode);
}

static int isValidName(const char *s) {
    if (!s[0]) return 0;
    for (; *s; s++)
        if (!isalpha((unsigned char)*s) && *s != ' ') return 0;
    return 1;
}

static int readValidName(const char *prompt, char *out, size_t size) {
    while (1) {
        printf("%s", prompt);
        if (!readLine(out, size)) return 0;
        if (isValidName(out)) return 1;
        printf("Invalid name (letters and spaces only). Try again.\n");
    }
}

static void printInventoryBook(const InventoryBook *b, int available) {
    printf("  Book ID    : %d\n", b->id);
    printf("  Book Name  : %s\n", b->book);
    printf("  Author     : %s\n", b->author);
    printf("  Total Copies: %d\n", b->totalCopies);
    printf("  Available   : %d\n", available);
}

/* ---------- Core Features ---------- */

static int countIssued(int id) {
    Issue issue;
    int count = 0;
    FILE *fp = openFile(ISSUES_FILE, "rb");
    while (fread(&issue, sizeof(issue), 1, fp) == 1)
        if (issue.id == id) count++;
    if (ferror(fp)) {
        fclose(fp);
        fprintf(stderr, "Error reading issue records.\n");
        exit(EXIT_FAILURE);
    }
    fclose(fp);
    return count;
}

static int findInventoryBook(int id, InventoryBook *result) {
    InventoryBook book;
    FILE *fp = openFile(INVENTORY_FILE, "rb");
    while (fread(&book, sizeof(book), 1, fp) == 1) {
        if (book.id == id) {
            if (result) *result = book;
            fclose(fp);
            return 1;
        }
    }
    if (ferror(fp)) {
        fclose(fp);
        fprintf(stderr, "Error reading inventory.\n");
        exit(EXIT_FAILURE);
    }
    fclose(fp);
    return 0;
}

static void migrateLegacyBooks(void) {
    FILE *source = fopen(FILE_NAME, "rb");
    if (!source) return;
    if (fseek(source, (long)sizeof(Header), SEEK_SET) != 0) {
        fclose(source);
        fprintf(stderr, "Could not read legacy book records.\n");
        exit(EXIT_FAILURE);
    }

    LegacyBook oldBook;
    while (fread(&oldBook, sizeof(oldBook), 1, source) == 1) {
        if (oldBook.id <= 0 || !oldBook.book[0] || !oldBook.author[0] ||
            !oldBook.student[0]) continue;

        InventoryBook book;
        FILE *inventory = openFile(INVENTORY_FILE, "rb+");
        int found = 0;
        while (fread(&book, sizeof(book), 1, inventory) == 1) {
            if (book.id == oldBook.id) {
                book.totalCopies++;
                if (fseek(inventory, -(long)sizeof(book), SEEK_CUR) != 0 ||
                    fwrite(&book, sizeof(book), 1, inventory) != 1) {
                    fclose(inventory);
                    fclose(source);
                    fprintf(stderr, "Could not migrate legacy inventory.\n");
                    exit(EXIT_FAILURE);
                }
                found = 1;
                break;
            }
        }
        if (ferror(inventory)) {
            fclose(inventory);
            fclose(source);
            fprintf(stderr, "Could not read inventory during migration.\n");
            exit(EXIT_FAILURE);
        }
        if (!found) {
            memset(&book, 0, sizeof(book));
            book.id = oldBook.id;
            memcpy(book.book, oldBook.book, sizeof(book.book));
            memcpy(book.author, oldBook.author, sizeof(book.author));
            book.totalCopies = 1;
            if (fwrite(&book, sizeof(book), 1, inventory) != 1) {
                fclose(inventory);
                fclose(source);
                fprintf(stderr, "Could not migrate legacy inventory.\n");
                exit(EXIT_FAILURE);
            }
        }
        fclose(inventory);

        Issue issue = {0};
        issue.id = oldBook.id;
        memcpy(issue.student, oldBook.student, sizeof(issue.student));
        issue.issue = oldBook.issue;
        FILE *issues = openFile(ISSUES_FILE, "ab");
        if (fwrite(&issue, sizeof(issue), 1, issues) != 1) {
            fclose(issues);
            fclose(source);
            fprintf(stderr, "Could not migrate legacy issue records.\n");
            exit(EXIT_FAILURE);
        }
        fclose(issues);
    }
    if (ferror(source)) {
        fclose(source);
        fprintf(stderr, "Error reading legacy book records.\n");
        exit(EXIT_FAILURE);
    }
    fclose(source);
}

static void initCatalog(void) {
    FILE *fp = fopen(INVENTORY_FILE, "rb");
    if (fp) {
        fclose(fp);
    } else {
        fp = openFile(INVENTORY_FILE, "wb");
        fclose(fp);
        migrateLegacyBooks();
    }

    fp = fopen(ISSUES_FILE, "rb");
    if (fp) {
        fclose(fp);
    } else {
        fp = openFile(ISSUES_FILE, "wb");
        fclose(fp);
    }
}

static void initDB(void) {
    FILE *fp = fopen(FILE_NAME, "rb");
    if (fp) {
        if (fseek(fp, 0, SEEK_END) == 0) {
            long size = ftell(fp);
            fclose(fp);
            if (size >= (long)sizeof(Header)) return;
        } else {
            fclose(fp);
        }
    }
    fp = openDB("wb");
    Header h = {"Admin", "1234"};
    fwrite(&h, sizeof(h), 1, fp);
    fclose(fp);
}

static void addBook(void) {
    InventoryBook b = {0};
    printHeader("ADD BOOK TO INVENTORY");

    printf("Book ID      : ");
    if (!readInt(&b.id)) { printf("Invalid book ID.\n"); return; }
    if (b.id <= 0) { printf("Book ID must be a positive number.\n"); return; }
    if (findInventoryBook(b.id, NULL)) {
        printf("That book ID already exists. Use a unique ID for each title.\n");
        pauseScreen();
        return;
    }
    if (!readValidName("Book Name    : ", b.book, NAME_LEN)) return;
    if (!readValidName("Author Name  : ", b.author, NAME_LEN)) return;
    printf("Total copies : ");
    if (!readInt(&b.totalCopies) || b.totalCopies <= 0) {
        printf("Total copies must be a positive number.\n");
        return;
    }

    FILE *fp = openFile(INVENTORY_FILE, "ab");
    if (fwrite(&b, sizeof(b), 1, fp) == 1)
        printf("\nBook added to inventory.\n");
    else
        printf("\nFailed to save.\n");
    if (fclose(fp) != 0) printf("Error closing database.\n");
    pauseScreen();
}

static void searchBooks(void) {
    char query[NAME_LEN];
    InventoryBook b;
    int found = 0;
    printHeader("SEARCH BOOKS");

    printf("Enter Book Name: ");
    if (!readLine(query, sizeof(query))) return;

    FILE *fp = openFile(INVENTORY_FILE, "rb");
    while (fread(&b, sizeof(b), 1, fp) == 1) {
        if (strcmp(b.book, query) == 0) {
            printf("\n");
            printInventoryBook(&b, b.totalCopies - countIssued(b.id));
            found = 1;
        }
    }
    if (ferror(fp)) {
        fclose(fp);
        fprintf(stderr, "Error reading inventory.\n");
        exit(EXIT_FAILURE);
    }
    fclose(fp);
    if (!found) printf("\nNo matching record found.\n");
    pauseScreen();
}

static void viewBooks(void) {
    InventoryBook b;
    int count = 0;
    printHeader("VIEW ALL BOOKS");

    FILE *fp = openFile(INVENTORY_FILE, "rb");
    while (fread(&b, sizeof(b), 1, fp) == 1) {
        printf("\n--- Book #%d ---\n", ++count);
        printInventoryBook(&b, b.totalCopies - countIssued(b.id));
    }
    if (ferror(fp)) {
        fclose(fp);
        fprintf(stderr, "Error reading inventory.\n");
        exit(EXIT_FAILURE);
    }
    fclose(fp);
    if (!count) printf("\nNo records found.\n");
    pauseScreen();
}

static void deleteBook(void) {
    int targetId, found = 0;
    InventoryBook b;
    printHeader("DELETE BOOK");

    printf("Enter Book ID to delete: ");
    if (!readInt(&targetId)) { printf("Invalid book ID.\n"); return; }

    if (countIssued(targetId) > 0) {
        printf("\nCannot delete a book while copies are issued.\n");
        pauseScreen();
        return;
    }

    FILE *fp = openFile(INVENTORY_FILE, "rb");
    FILE *tmp = fopen("tmp.bin", "wb");
    if (!tmp) { fclose(fp); perror("Error creating temp file"); return; }

    while (fread(&b, sizeof(b), 1, fp) == 1) {
        if (b.id == targetId) found = 1;
        else fwrite(&b, sizeof(b), 1, tmp);
    }
    if (ferror(fp) || ferror(tmp)) {
        fclose(fp);
        fclose(tmp);
        remove("tmp.bin");
        fprintf(stderr, "Error rewriting inventory.\n");
        pauseScreen();
        return;
    }
    fclose(fp);
    fclose(tmp);

    if (found) {
        if (remove(INVENTORY_FILE) != 0) {
            perror("Error replacing inventory");
            remove("tmp.bin");
        } else if (rename("tmp.bin", INVENTORY_FILE) != 0) {
            perror("Error renaming temporary inventory");
            remove("tmp.bin");
        } else {
            printf("\nBook deleted successfully.\n");
        }
    } else {
        remove("tmp.bin");
        printf("\nRecord not found.\n");
    }
    pauseScreen();
}

static void issueBook(void) {
    InventoryBook book;
    Issue issue = {0};
    int id;
    printHeader("ISSUE BOOK");

    if (!readValidName("Student Name : ", issue.student, NAME_LEN)) return;
    printf("Book ID      : ");
    if (!readInt(&id) || id <= 0) {
        printf("Invalid book ID.\n");
        return;
    }
    if (!findInventoryBook(id, &book)) {
        printf("\nBook ID not found in inventory.\n");
        pauseScreen();
        return;
    }
    int available = book.totalCopies - countIssued(id);
    if (available < 1) {
        printf("\nCannot issue this book: no copies available right now.\n");
        pauseScreen();
        return;
    }

    time_t now = time(NULL);
    if (now == (time_t)-1) {
        fprintf(stderr, "Could not determine today's date.\n");
        return;
    }
    struct tm *today = localtime(&now);
    if (!today) {
        fprintf(stderr, "Could not determine today's date.\n");
        return;
    }
    issue.id = id;
    issue.issue.dd = today->tm_mday;
    issue.issue.mm = today->tm_mon + 1;
    issue.issue.yyyy = today->tm_year + 1900;

    FILE *fp = openFile(ISSUES_FILE, "ab");
    if (fwrite(&issue, sizeof(issue), 1, fp) == 1)
        printf("\nBook issued to %s. Copies remaining in library: %d\n",
               issue.student, available - 1);
    else
        printf("\nFailed to save issue record.\n");
    if (fclose(fp) != 0) printf("Error closing issue records.\n");
    pauseScreen();
}

static void viewIssuedBooks(void) {
    Issue issue;
    InventoryBook book;
    int count = 0;
    printHeader("VIEW ISSUED BOOKS");

    FILE *fp = openFile(ISSUES_FILE, "rb");
    while (fread(&issue, sizeof(issue), 1, fp) == 1) {
        printf("\n--- Issued Book #%d ---\n", ++count);
        printf("  Book ID    : %d\n", issue.id);
        if (findInventoryBook(issue.id, &book)) {
            printf("  Book Name  : %s\n", book.book);
            printf("  Author     : %s\n", book.author);
        } else {
            printf("  Book Name  : [Not found in inventory]\n");
            printf("  Author     : [Not found in inventory]\n");
        }
        printf("  Student    : %s\n", issue.student);
        printf("  Issue Date : %02d-%02d-%04d\n",
               issue.issue.dd, issue.issue.mm, issue.issue.yyyy);
    }
    if (ferror(fp)) {
        fclose(fp);
        fprintf(stderr, "Error reading issue records.\n");
        exit(EXIT_FAILURE);
    }
    fclose(fp);
    if (!count) printf("\nNo issued books found.\n");
    pauseScreen();
}

static void returnBook(void) {
    Issue issue;
    char student[NAME_LEN];
    int id, found = 0;
    printHeader("RETURN BOOK");

    printf("Student Name : ");
    if (!readLine(student, sizeof(student)) || !student[0]) {
        printf("Student name cannot be empty.\n");
        return;
    }
    printf("Book ID      : ");
    if (!readInt(&id) || id <= 0) {
        printf("Invalid book ID.\n");
        return;
    }

    FILE *fp = openFile(ISSUES_FILE, "rb");
    FILE *tmp = fopen("tmp.bin", "wb");
    if (!tmp) {
        fclose(fp);
        perror("Error creating temporary issue file");
        return;
    }
    while (fread(&issue, sizeof(issue), 1, fp) == 1) {
        if (!found && issue.id == id && strcmp(issue.student, student) == 0) {
            found = 1;
            continue;
        }
        if (fwrite(&issue, sizeof(issue), 1, tmp) != 1) {
            fclose(fp);
            fclose(tmp);
            remove("tmp.bin");
            fprintf(stderr, "Error rewriting issue records.\n");
            pauseScreen();
            return;
        }
    }
    if (ferror(fp)) {
        fclose(fp);
        fclose(tmp);
        remove("tmp.bin");
        fprintf(stderr, "Error reading issue records.\n");
        pauseScreen();
        return;
    }
    fclose(fp);
    fclose(tmp);

    if (!found) {
        remove("tmp.bin");
        printf("\nNo matching issue found.\n");
    } else if (remove(ISSUES_FILE) != 0) {
        perror("Error replacing issue records");
        remove("tmp.bin");
    } else if (rename("tmp.bin", ISSUES_FILE) != 0) {
        perror("Error renaming temporary issue records");
        remove("tmp.bin");
    } else {
        printf("\nBook returned successfully.\n");
    }
    pauseScreen();
}

static int updateCredentials(void) {
    Header h = {0};
    printHeader("UPDATE CREDENTIALS");

    printf("New Username: ");
    if (!readLine(h.user, CRED_LEN)) return 0;
    printf("New Password: ");
    if (!readLine(h.pass, CRED_LEN)) return 0;
    if (!h.user[0] || !h.pass[0]) {
        printf("\nUsername and password cannot be empty.\n");
        pauseScreen();
        return 0;
    }

    FILE *fp = openDB("rb+");
    if (fwrite(&h, sizeof(h), 1, fp) == 1) {
        printf("\nCredentials updated. Please log in again.\n");
    } else {
        printf("\nFailed to update credentials.\n");
    }
    if (fclose(fp) != 0) printf("Error closing database.\n");
    pauseScreen();
    return 1;
}

static void about(void) {
    printHeader("ABOUT");
    printf("  Library Management System\n");
    printf("  Made by: Himanshu Notani(44)\n  Manavprem Mandal(37)\n  Jiya Makhija(36)\n  Soniya Vallechha(61)\n  Version: 1.4\n");
    pauseScreen();
}

static int login(void) {
    Header saved;
    char user[CRED_LEN], pass[CRED_LEN];
    FILE *fp = openDB("rb");
    int ok = fread(&saved, sizeof(saved), 1, fp) == 1;
    fclose(fp);
    if (!ok) { printf("Could not read credentials.\n"); return 0; }

    printHeader("LOGIN");
    for (int tries = 0; tries < 4; tries++) {
        printf("Username: ");
        if (!readLine(user, CRED_LEN)) return 0;
        printf("Password: ");
        if (!readLine(pass, CRED_LEN)) return 0;

        if (strcmp(user, saved.user) == 0 && strcmp(pass, saved.pass) == 0)
            return 1;
        printf("Login failed. Try again (%d left).\n\n", 3 - tries);
    }
    printf("Too many failed attempts.\n");
    pauseScreen();
    return 0;
}

static int menu(void) {
    int choice;
    while (1) {
        printHeader("MAIN MENU");
        printf("1. Add Book to Inventory\n2. Search Books\n3. View Books\n"
               "4. Delete Book\n5. Issue Book\n6. Return Book\n"
               "7. View Issued Books\n8. Update Password\n9. About\n"
               "10. Exit\n\nEnter choice: ");
        if (!readInt(&choice)) {
            if (feof(stdin)) return 0;
            printf("Invalid input. Enter a number.\n");
            continue;
        }
        switch (choice) {
            case 1: addBook(); break;
            case 2: searchBooks(); break;
            case 3: viewBooks(); break;
            case 4: deleteBook(); break;
            case 5: issueBook(); break;
            case 6: returnBook(); break;
            case 7: viewIssuedBooks(); break;
            case 8: if (updateCredentials()) return 1; break;
            case 9: about(); break;
            case 10: printf("\nThank you!\n"); return 0;
            default: printf("Invalid choice. Try again.\n");
        }
    }
}

int main(void) {
    initDB();
    initCatalog();
    while (login()) {
        if (!menu()) break;
    }
    return 0;
}