///////////////////////////////////////////////////////////////////////////
// C++ code generated with wxFormBuilder (version 4.2.1-0-g80c4cb6)
// http://www.wxformbuilder.org/
//
// PLEASE DO *NOT* EDIT THIS FILE!
///////////////////////////////////////////////////////////////////////////

#include "PracticePanel.h"

///////////////////////////////////////////////////////////////////////////

PracticePanel::PracticePanel(wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style, const wxString& name) : wxPanel(parent, id, pos, size, style, name)
{
	wxBoxSizer* bSizer1;
	bSizer1 = new wxBoxSizer(wxVERTICAL);

	m_equationText = new wxStaticText(this, wxID_ANY, _("MyLabel"), wxDefaultPosition, wxDefaultSize, wxALIGN_CENTER_HORIZONTAL);
	m_equationText->Wrap(-1);
	m_equationText->SetFont(wxFont(80, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD, false, wxEmptyString));
	m_equationText->SetForegroundColour(wxColour(255, 255, 255));
	m_equationText->SetBackgroundColour(wxColour(0, 0, 0));

	bSizer1->Add(m_equationText, 0, wxALIGN_CENTER | wxALL | wxEXPAND, 5);

	m_statesText = new wxStaticText(this, wxID_ANY, _("MyLabel"), wxDefaultPosition, wxDefaultSize, 0);
	m_statesText->Wrap(-1);
	bSizer1->Add(m_statesText, 0, wxALIGN_CENTER | wxALL, 5);

	m_inputText = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, 0);
	m_inputText->SetFont(wxFont(40, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL, false, wxEmptyString));

	bSizer1->Add(m_inputText, 0, wxALIGN_CENTER | wxALL, 5);


	this->SetSizer(bSizer1);
	this->Layout();
}

PracticePanel::~PracticePanel()
{
}
