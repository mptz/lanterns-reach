#pragma once
// The Surveyor's turn as an actor (versions.md v0.2.32 b, c): mail from the
// frame thread (SurveyorDraw::Mail), each turn SurveyorDraw::turn, on the
// Dispenser's urgent lane (mail_actor.h).

#include "mail_actor.h"
#include "surveyor_draw.h"

class SurveyorActor : public MailActor<SurveyorDraw::Mail, SurveyorDraw::Output> {
public:
    explicit SurveyorActor(SurveyorDraw& view) : MailActor([&view](SurveyorDraw::Mail m) { return view.turn(std::move(m)); }) {}
};
