/* Smallest possible downstream program: prints the library version and the
 * JSON metadata of the archive given on the command line. */

#include <spring2/spring2.h>

#include <stdio.h>

int main(int argc, char **argv) {
  char *json = NULL;
  int status = SPRING2_OK;

  if (argc != 2) {
    if (fputs("usage: ", stderr) == EOF || fputs(argv[0], stderr) == EOF ||
        fputs(" <archive.sp>\n", stderr) == EOF) {
      return 1;
    }
    return 2;
  }
  if (printf("libspring2 %s (API %d)\n", spring2_version(),
             spring2_api_version()) < 0) {
    return 1;
  }
  status = spring2_archive_info_json(argv[1], &json);
  if (status != SPRING2_OK) {
    if (fputs(spring2_status_string(status), stderr) == EOF ||
        fputs(": ", stderr) == EOF ||
        fputs(spring2_last_error(), stderr) == EOF ||
        fputc('\n', stderr) == EOF) {
      return 1;
    }
    return 1;
  }
  if (fputs(json, stdout) == EOF) {
    spring2_string_free(json);
    return 1;
  }
  spring2_string_free(json);
  return 0;
}
