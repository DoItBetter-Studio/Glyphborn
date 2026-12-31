#ifndef VEC3_H
#define VEC3_H


typedef struct
{
	float x;
	float y;
	float z;
} Vec3;

/* World positions. Precise anywhere on the map; convert to float only after
 * subtracting the camera. */
typedef struct
{
	double x;
	double y;
	double z;
} DVec3;

Vec3 vec3_add(Vec3 a, Vec3 b);
Vec3 vec3_sub(Vec3 a, Vec3 b);
Vec3 vec3_scale(Vec3 v, float scalar);
Vec3 vec3_normalize(Vec3 v);
Vec3 vec3_neg(Vec3 v);
Vec3 vec3_cross(Vec3 a, Vec3 b);

float vec3_dot(Vec3 a, Vec3 b);
float vec3_length(Vec3 v);

#endif // !VEC3_H