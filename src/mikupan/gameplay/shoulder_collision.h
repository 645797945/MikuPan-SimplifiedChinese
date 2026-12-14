#pragma once

namespace ShoulderCollision
{
void BeginScene(int room, const float* player, float range);
void EndScene();
bool Collecting();
void AddStrip(const float* matrix, const float* vertices, int count, int stride);
bool HasGeometry(int room);
float Sweep(int room, const float* from, const float* to);
}
