#include "entities/Film.h"
#include "shared/helpers/FieldValidation.h"
#include "shared/helpers/TextNormalization.h"

Film::Film(EntityId id, std::string title, std::int64_t durationMinutes, bool isDeleted)
{
    this->id_ = field_validation::requirePositiveNumber(id, "Film ID");
    this->title_ = field_validation::validateAndTrimName(title);
    this->normalizedTitle_ = text_normalization::normalize(this->title_);
    this->durationMinutes_ = field_validation::requirePositiveNumber(durationMinutes, "Duration");
    this->isDeleted_ = isDeleted;
}

EntityId Film::id() const
{
    return this->id_;
}

const std::string& Film::title() const
{
    return this->title_;
}

const std::u32string& Film::normalizedTitle() const
{
    return this->normalizedTitle_;
}

std::int64_t Film::durationMinutes() const
{
    return this->durationMinutes_;
}

bool Film::isDeleted() const
{
    return this->isDeleted_;
}
