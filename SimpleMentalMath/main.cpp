#include "main.h"


int main(int argc, char** argv)
{
	MainWindow* wnd = new MainWindow(0, 0, 300, 600);
	wnd->show();
	return Fl::run();
}