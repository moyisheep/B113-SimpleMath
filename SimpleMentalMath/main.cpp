#include "main.h"



bool MyApp::OnInit()
{
	auto* frame = new SimpleMentalMathFrame(nullptr, -1, "Simple Mental Math");
	frame->Show(true);
	return true;
}


wxIMPLEMENT_APP(MyApp);