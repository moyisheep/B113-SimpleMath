#include "MainWindow.h"

MainWindow::MainWindow(int x, int y, int width, int height, char* txt)
: Fl_Window(x, y, width, height, txt)
{
	begin();
	boxCtrl = new Fl_Box(0, 0, width, 100);
	boxCtrl->label("35 + 24 = ?2 ");

	inputCtrl = new Fl_Input(0, 100, width, 100);
	outputCtrl = new Fl_Output(0, 200, width, 100, "35/64 correct");
	end();
	
}

void MainWindow::setEquation(const char* equation)
{

}

char* MainWindow::getEquation()
{
	return nullptr;
}
