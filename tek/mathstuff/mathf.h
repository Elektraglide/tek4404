/* 
 * mathf.h -- float math functions
 *
 * In order to avoid C compiler converting params / results to double 
 * we use a union of float and int
 */

typedef union
{
    float fv;
    int iv;
} real;

typedef struct
{
    real x, y, z;
} vec3;

typedef struct
{
    vec3 row0;
    vec3 row1;
    vec3 row2;
} mat33;


extern int setFSR();
extern int getFSR();
extern int ftoi();
extern int ftori();
extern int mulf();
extern int divf();
extern int addf();
extern int subf();
extern int maddf();

extern int _vmload0123f();
extern int _vmload4567f();
extern int vmdotf();
extern int vmmulf();
extern int vmdivf();
extern int vmaddf();
extern int vmsubf();

extern int BADvmmulf();
extern int rawLFSR();
extern int rawSFSR();
