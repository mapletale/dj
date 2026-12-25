#pragma once
#include <memory>

// The voice of the mechanism, synthesised on the spot. No samples.
class Sounds
{
public:
    enum Name { Key, Flip, Land, Lift, Whirr, Needle, Count };

    Sounds();
    ~Sounds();
    void play(Name name, double volume); // never blocks

private:
    struct Private;
    std::unique_ptr<Private> d;
};
