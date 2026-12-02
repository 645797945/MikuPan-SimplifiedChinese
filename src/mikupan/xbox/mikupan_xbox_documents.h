#pragma once

namespace MikuPan::Xbox
{
bool FatalDocumentsActive();
bool IsFatalDocument(int category, int slot);
bool XboxDocumentTextAvailable();
const unsigned char* XboxDocumentMessage(int category, int slot);
int XboxDocumentPageCount(int category, int slot);

void ActivateNightFourDocuments();
void ActivatePostWarriorDocument();
} // namespace MikuPan::Xbox
