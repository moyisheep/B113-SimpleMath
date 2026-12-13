#pragma once
#include <FL/Fl.h>
#include <FL/Fl_Window.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Output.H>



class MainWindow: public Fl_Window
{
public:
	MainWindow(int x, int y, int width, int height, char* txt=0);
	void setEquation(const char* equation);
	const char* getEquation();
	static void OnInput(Fl_Widget* w, void* data);
private:
	Fl_Box* boxCtrl = nullptr;
	Fl_Input* inputCtrl = nullptr;
	Fl_Output* outputCtrl = nullptr;
 
};

