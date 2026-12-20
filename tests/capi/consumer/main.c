/* Smallest possible downstream program: prints the library version and the
 * JSON metadata of the archive given on the command line. */

#include <spring2/spring2.h>

#include <stdio.h>

int main(int argc, char **argv) {
  char *json = NULL;
  int status;

  if (argc != 2) {
    fprintf(stderr, "usage: %s <archive.sp>\n", argv[0]);
    return 2;
  }
  printf("libspring2 %s (API %d)\n", spring2_version(), spring2_api_version());
  status = spring2_archive_info_json(argv[1], &json);
  if (status != SPRING2_OK) {
    fprintf(stderr, "%s: %s\n", spring2_status_string(status),
            spring2_last_error());
    return 1;
  }
  fputs(json, stdout);
  spring2_string_free(json);
  return 0;
}
