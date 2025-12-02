#include <stdio.h>
#include <string.h>

#include "file_list.h"
#include "minitar.h"
// Declaring helper functions that I use in minitar.c
int is_present(const char *archive_name, const file_list_t *files);
void print_list(file_list_t *files);

int main(int argc, char **argv) {
    if (argc < 4) {
        printf("Usage: %s -c|a|t|u|x -f ARCHIVE [FILE...]\n", argv[0]);
        return 0;
    }
    int i = 4;

    file_list_t files;
    file_list_init(&files);
    // Adding the files listed in the command line arguments to the file list
    while (argv[i] != NULL) {
        file_list_add(&files, argv[i]);
        i++;
    }

    // Making sure -f is in the command line arguments
    if (strcmp(argv[2], "-f") != 0) {
        return 1;
    }

    // Finding the command and calling the correct fucntion
    if (strcmp(argv[1], "-c") == 0) {
        create_archive(argv[3], &files);

    } else if (strcmp(argv[1], "-a") == 0) {
        append_files_to_archive(argv[3], &files);
    }

    else if (strcmp(argv[1], "-t") == 0) {
        // Ensuring that the file list is successfully retrieved before the files are printed
        if (get_archive_file_list(argv[3], &files) == 0) {
            print_list(&files);
        } else {
            file_list_clear(&files);
            return 1;
        }

    } else if (strcmp(argv[1], "-u") == 0) {
        // Ensuring that the files that are being updated exist in the current archive before they
        // are updated
        if (is_present(argv[3], &files) == -1) {
            printf("Error: One or more of the specified files is not already present in archive");
            file_list_clear(&files);
            return 1;
        }
        append_files_to_archive(argv[3], &files);

    } else if (strcmp(argv[1], "-x") == 0) {
        extract_files_from_archive(argv[3]);
    }

    file_list_clear(&files);
    return 0;
}
