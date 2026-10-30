/* SPDX-License-Identifier: Apache-2.0 */
/* GL stubs so tests/test_audio_layer.c can link src/ncz_audio_uniforms.c
 * without a GPU or an EGL surface. Nothing here ever runs: the layer test
 * reads ncz_audio_uniforms_snapshot() (no GL) and never calls the upload. */
#include <GLES3/gl32.h>

GLint glGetUniformLocation(GLuint program, const GLchar *name) {
    (void)program;
    (void)name;
    return -1;
}
void glUniform4f(GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    (void)location; (void)x; (void)y; (void)z; (void)w;
}
void glUniform2f(GLint location, GLfloat x, GLfloat y) {
    (void)location; (void)x; (void)y;
}
void glUniform1i(GLint location, GLint v0) { (void)location; (void)v0; }
void glUniform1fv(GLint location, GLsizei count, const GLfloat *value) {
    (void)location; (void)count; (void)value;
}
