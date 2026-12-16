// Declare the editor-only blip asset commandlet.
#pragma once

#include "Commandlets/Commandlet.h"
#include "BlipAuthor.generated.h"

UCLASS()
class UBlipAuthorCommandlet : public UCommandlet
{
    GENERATED_BODY()

public:
    // Generate the blip assets.
    int32 Main(const FString& Params) override;
};
