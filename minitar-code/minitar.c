#include "minitar.h"

#include <fcntl.h>
#include <grp.h>
#include <math.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <unistd.h>

#define NUM_TRAILING_BLOCKS 2
#define MAX_MSG_LEN 128
#define BLOCK_SIZE 512

// Constants for tar compatibility information
#define MAGIC "ustar"

// Constants to represent different file types
// We'll only use regular files in this project
#define REGTYPE '0'
#define DIRTYPE '5'

/*
 * Helper function to compute the checksum of a tar header block
 * Performs a simple sum over all bytes in the header in accordance with POSIX
 * standard for tar file structure.
 */
void compute_checksum(tar_header *header) {
    // Have to initially set header's checksum to "all blanks"
    memset(header->chksum, ' ', 8);
    unsigned sum = 0;
    char *bytes = (char *) header;
    for (int i = 0; i < sizeof(tar_header); i++) {
        sum += bytes[i];
    }
    snprintf(header->chksum, 8, "%07o", sum);
}

/*
 * Populates a tar header block pointed to by 'header' with metadata about
 * the file identified by 'file_name'.
 * Returns 0 on success or -1 if an error occurs
 */
int fill_tar_header(tar_header *header, const char *file_name) {
    memset(header, 0, sizeof(tar_header));
    char err_msg[MAX_MSG_LEN];
    struct stat stat_buf;
    // stat is a system call to inspect file metadata
    if (stat(file_name, &stat_buf) != 0) {
        snprintf(err_msg, MAX_MSG_LEN, "Failed to stat file %s", file_name);
        perror(err_msg);
        return -1;
    }

    strncpy(header->name, file_name, 100);    // Name of the file, null-terminated string
    snprintf(header->mode, 8, "%07o",
             stat_buf.st_mode & 07777);    // Permissions for file, 0-padded octal

    snprintf(header->uid, 8, "%07o", stat_buf.st_uid);    // Owner ID of the file, 0-padded octal
    struct passwd *pwd = getpwuid(stat_buf.st_uid);       // Look up name corresponding to owner ID
    if (pwd == NULL) {
        snprintf(err_msg, MAX_MSG_LEN, "Failed to look up owner name of file %s", file_name);
        perror(err_msg);
        return -1;
    }
    strncpy(header->uname, pwd->pw_name, 32);    // Owner name of the file, null-terminated string

    snprintf(header->gid, 8, "%07o", stat_buf.st_gid);    // Group ID of the file, 0-padded octal
    struct group *grp = getgrgid(stat_buf.st_gid);        // Look up name corresponding to group ID
    if (grp == NULL) {
        snprintf(err_msg, MAX_MSG_LEN, "Failed to look up group name of file %s", file_name);
        perror(err_msg);
        return -1;
    }
    strncpy(header->gname, grp->gr_name, 32);    // Group name of the file, null-terminated string

    snprintf(header->size, 12, "%011o",
             (unsigned) stat_buf.st_size);    // File size, 0-padded octal
    snprintf(header->mtime, 12, "%011o",
             (unsigned) stat_buf.st_mtime);    // Modification time, 0-padded octal
    header->typeflag = REGTYPE;                // File type, always regular file in this project
    strncpy(header->magic, MAGIC, 6);          // Special, standardized sequence of bytes
    memcpy(header->version, "00", 2);          // A bit weird, sidesteps null termination
    snprintf(header->devmajor, 8, "%07o",
             major(stat_buf.st_dev));    // Major device number, 0-padded octal
    snprintf(header->devminor, 8, "%07o",
             minor(stat_buf.st_dev));    // Minor device number, 0-padded octal

    compute_checksum(header);
    return 0;
}

/*
 * Removes 'nbytes' bytes from the file identified by 'file_name'
 * Returns 0 upon success, -1 upon error
 * Note: This function uses lower-level I/O syscalls (not stdio), which we'll learn about later
 */
int remove_trailing_bytes(const char *file_name, size_t nbytes) {
    char err_msg[MAX_MSG_LEN];
    struct stat stat_buf;
    if (stat(file_name, &stat_buf) != 0) {
        snprintf(err_msg, MAX_MSG_LEN, "Failed to stat file %s", file_name);
        perror(err_msg);
        return -1;
    }

    off_t file_size = stat_buf.st_size;
    if (nbytes > file_size) {
        file_size = 0;
    } else {
        file_size -= nbytes;
    }

    if (truncate(file_name, file_size) != 0) {
        snprintf(err_msg, MAX_MSG_LEN, "Failed to truncate file %s", file_name);
        perror(err_msg);
        return -1;
    }
    return 0;
}

int create_archive(const char *archive_name, const file_list_t *files) {
    // Creating the archive pointer, opening the file, and making sure the file is opened properly
    FILE *archive;
    archive = fopen(archive_name, "w");
    if (archive == NULL) {
        perror("Error opening file");

        return -1;
    }
    // Setting the node pointer we will use to iterate through the files
    node_t *current = files->head;

    while (current != NULL) {
        // Opening the next file in the list and ensuring the file is opened properly
        FILE *current_file = fopen(current->name, "r");
        if (current_file == NULL) {
            perror("Error opening file");
            fclose(archive);

            return -1;
        }
        // Creating the header and writing it to the archive
        tar_header header;
        fill_tar_header(&header, current->name);
        fwrite(&header, BLOCK_SIZE, 1, archive);

        // Creating the buffer used to stored data read from current_file
        char buffer[BLOCK_SIZE] = {0};
        size_t bytes;

        // Reading the current file and writing into the archive in 512 byte blocks
        while ((bytes = fread(buffer, 1, BLOCK_SIZE, current_file)) > 0) {
            fwrite(buffer, BLOCK_SIZE, 1, archive);
        }
        // Error check to make sure there was no error when reading through the file
        if (ferror(current_file)) {
            perror("Reading error");
            fclose(archive);
            fclose(current_file);
            return -1;
        }

        // Closing the current file and moving to the next one
        fclose(current_file);
        current = current->next;
    }
    // Once all the files are read, this adds the footer blocks to the archive and closes it
    char zero_blocks[BLOCK_SIZE * 2] = {0};
    fwrite(zero_blocks, BLOCK_SIZE, NUM_TRAILING_BLOCKS, archive);
    fclose(archive);

    return 0;
}
// Helper function used to make sure the updated files are already in the archive
int is_present(const char *archive_name, const file_list_t *files) {
    // current_files will be used to keep track of all the files currently in the archive/
    file_list_t current_files;
    file_list_init(&current_files);
    // Creating the archive pointer, opening the file, and making sure the file is opened properly
    FILE *archive;
    archive = fopen(archive_name, "r");
    if (archive == NULL) {
        perror("Error opening file");
        file_list_clear(&current_files);

        return -1;
    }
    // Finding the total number of bytes in the file so we can properly iterate through it
    fseek(archive, 0, SEEK_END);
    int end_num = ftell(archive);
    fseek(archive, 0, SEEK_SET);

    // Iterating through the archive and storing the file names in the same way
    // as the get_archive_file_list function
    while (ftell(archive) < (end_num - 1024)) {
        tar_header header;
        fread(&header, 1, BLOCK_SIZE, archive);

        if (header.name[0] == '\0') {
            break;
        }

        file_list_add(&current_files, header.name);
        int file_size;
        sscanf(header.size, "%o", &file_size);
        int blocks = (file_size + BLOCK_SIZE - 1) / BLOCK_SIZE;
        fseek(archive, (blocks) *BLOCK_SIZE, SEEK_CUR);
    }

    // Use the completed current_files list to see if the files that want to be updated
    // is a subset of the files that are already in the archive
    if (!file_list_is_subset(files, &current_files)) {
        fclose(archive);
        file_list_clear(&current_files);
        return -1;
    }
    // Close the archive and clear the current_files list
    fclose(archive);
    file_list_clear(&current_files);
    return 0;
}

int append_files_to_archive(const char *archive_name, const file_list_t *files) {
    // Creating the archive pointer, opening the file, and making sure the file is opened properly
    FILE *archive;
    archive = fopen(archive_name, "a");
    if (archive == NULL) {
        perror("Error opening file");

        return -1;
    }
    // Check to make sure the footer blocks are removed properly
    if (remove_trailing_bytes(archive_name, 1024) == -1) {
        perror("Error removing bytes");
        fclose(archive);
        return -1;
    }
    // Jumping to the end of the current archive
    fseek(archive, 0, SEEK_END);

    node_t *current = files->head;
    // Iterates through the files and writes them to the archive
    // in the exact same way as the create_archive function
    while (current != NULL) {
        FILE *current_file = fopen(current->name, "r");
        if (current_file == NULL) {
            perror("Error opening file");
            fclose(archive);
            return -1;
        }
        tar_header header;
        fill_tar_header(&header, current->name);
        fwrite(&header, BLOCK_SIZE, 1, archive);

        char buffer[BLOCK_SIZE] = {0};
        size_t bytes;

        while ((bytes = fread(buffer, 1, BLOCK_SIZE, current_file)) > 0) {
            fwrite(buffer, BLOCK_SIZE, 1, archive);
        }

        if (ferror(current_file)) {
            perror("Reading/Writing error");
            fclose(archive);
            fclose(current_file);
            return -1;
        }

        fclose(current_file);
        current = current->next;
    }

    // Once all the files are read, this adds the footer blocks to the archive and closes it
    char zero_blocks[BLOCK_SIZE * 2] = {0};
    fwrite(zero_blocks, BLOCK_SIZE, NUM_TRAILING_BLOCKS, archive);
    fclose(archive);

    return 0;
}

// Helper function to print out files once the get_archive_file_list function returns
void print_list(file_list_t *files) {
    node_t *current = files->head;
    while (current != NULL) {
        printf("%s\n", current->name);
        current = current->next;
    }
}

int get_archive_file_list(const char *archive_name, file_list_t *files) {
    // Creating the archive pointer, opening the file, and making sure the file is opened properly
    FILE *archive;
    archive = fopen(archive_name, "r");
    if (archive == NULL) {
        perror("Error opening file");

        return -1;
    }

    // Finding the total number of bytes in the file so we can properly iterate through it
    fseek(archive, 0, SEEK_END);
    int end_num = ftell(archive);
    fseek(archive, 0, SEEK_SET);

    // Reads the header of the current block, adds the name of it to current_files,
    // and then uses the size of the file to jump to the next header block.
    while (ftell(archive) < (end_num - 1024)) {
        tar_header header;
        fread(&header, 1, BLOCK_SIZE, archive);

        if (header.name[0] == '\0') {
            break;
        }

        file_list_add(files, header.name);
        int file_size;
        sscanf(header.size, "%o", &file_size);
        int blocks = (file_size + BLOCK_SIZE - 1) / BLOCK_SIZE;
        fseek(archive, (blocks) *BLOCK_SIZE, SEEK_CUR);
    }
    // Close the archive ocnce the zero blocks are reached
    fclose(archive);
    return 0;
}

int extract_files_from_archive(const char *archive_name) {
    // Creating the archive pointer, opening the file, and making sure the file is opened properly
    FILE *archive;
    archive = fopen(archive_name, "r");
    if (archive == NULL) {
        perror("File does not exist");
        return -1;
    }

    // Finding the total number of bytes in the file so we can properly iterate through it
    fseek(archive, 0, SEEK_END);
    int end_num = ftell(archive);
    fseek(archive, 0, SEEK_SET);

    while (ftell(archive) < (end_num - 1024)) {
        // Reads and stores the header information of each file similar to previous functions
        tar_header header;
        FILE *current_file;
        fread(&header, 1, BLOCK_SIZE, archive);

        if (header.name[0] == '\0') {
            break;
        }
        // Opens the next file to extract and ensures that it was opened correctly
        // Unless the file already exist, this will create a new file in the current directory
        current_file = fopen(header.name, "w");
        if (current_file == NULL) {
            perror("Error opening file");
            fclose(archive);
            return -1;
        }
        // Reading the file size from the current file
        char buffer[BLOCK_SIZE] = {0};
        int file_size;
        sscanf(header.size, "%o", &file_size);
        int remaining_bytes = file_size;

        // Reading the file contents from the archive and writing them to the current file
        while ((remaining_bytes > 0)) {
            if (remaining_bytes < BLOCK_SIZE) {
                fread(buffer, 1, remaining_bytes, archive);
                fwrite(buffer, 1, remaining_bytes, current_file);
                remaining_bytes = 0;
            } else {
                fread(buffer, 1, BLOCK_SIZE, archive);
                fwrite(buffer, 1, BLOCK_SIZE, current_file);
                remaining_bytes -= BLOCK_SIZE;
            }
        }

        // Checking to make sure there were no errors when reading the file
        if (ferror(current_file)) {
            perror("Reading/Writing error");
            fclose(archive);
            fclose(current_file);
            return -1;
        }
        // Closing the current file, and jumps past the padding of the last block if there is any
        fclose(current_file);
        int padding = BLOCK_SIZE - (file_size % BLOCK_SIZE);
        if (padding != BLOCK_SIZE) {
            fseek(archive, padding, SEEK_CUR);
        }
    }
    // Closes the archive once all files are extracted
    fclose(archive);

    return 0;
}
