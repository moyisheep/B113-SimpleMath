#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Progress.H>
#include <FL/Fl_Int_Input.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Menu_Bar.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>
#include <FL/Fl_PNG_Image.H>
#include <cstdlib>
#include <ctime>
#include <string>
#include <sstream>
#include <vector>
#include <memory>
#include <cmath>
#include <map>

// 运算符枚举
enum Operator { ADD, SUB, MUL, DIV };

// 语言枚举
enum Language { ENGLISH, CHINESE };

// 练习设置结构体
struct PracticeSettings {
	std::vector<Operator> operators;
	int minDigits = 1;
	int maxDigits = 2;
	int questions = 10;
	Language lang = ENGLISH;
};

// 自定义进度条类 - 更美观的样式
class GradientProgress : public Fl_Progress {
public:
	GradientProgress(int x, int y, int w, int h, const char* l = 0)
		: Fl_Progress(x, y, w, h, l) {
		selection_color(fl_rgb_color(0, 150, 136)); // 青绿色
		color(fl_rgb_color(240, 240, 240)); // 浅灰色
		box(FL_FLAT_BOX);
	}

	void draw() override {
		// 绘制背景
		fl_color(color());
		fl_rectf(x(), y(), w(), h());

		// 绘制进度
		if (value() > 0) {
			int width = (int)(w() * (value() / (maximum() - minimum())));
			if (width > w()) width = w();

			// 创建渐变色
			Fl_Color start = fl_rgb_color(0, 150, 136);
			Fl_Color end = fl_rgb_color(46, 204, 113);

			for (int i = 0; i < width; i++) {
				float ratio = static_cast<float>(i) / width;
				Fl_Color c = fl_color_average(start, end, ratio);
				fl_color(c);
				fl_line(x() + i, y(), x() + i, y() + h());
			}

			// 添加高光效果
			fl_color(fl_rgb_color(255, 255, 255));
			fl_line(x(), y() + 1, x() + width, y() + 1);
		}

		// 绘制边框
		fl_color(fl_darker(FL_GRAY));
		fl_rect(x(), y(), w(), h());

		// 绘制文字
		char buf[128];
		//format(buf);
		fl_font(FL_HELVETICA, 12);
		fl_color(FL_BLACK);
		fl_draw(buf, x(), y(), w(), h(), FL_ALIGN_CENTER);
	}
};

// 自定义按钮类 - 扁平化设计
class FlatButton : public Fl_Button {
public:
	FlatButton(int x, int y, int w, int h, const char* l = 0)
		: Fl_Button(x, y, w, h, l) {
		box(FL_FLAT_BOX);
		down_box(FL_FLAT_BOX);
		color(fl_rgb_color(52, 152, 219));
		selection_color(fl_rgb_color(41, 128, 185));
		labelcolor(FL_WHITE);
		labelfont(FL_HELVETICA_BOLD);
	}
};

// 速算练习应用类
class MathPracticeApp {
private:
	// 主窗口和组件
	std::unique_ptr<Fl_Window> mainWindow;
	GradientProgress* progressBar;
	std::unique_ptr<Fl_Box> equationDisplay;
	std::unique_ptr<Fl_Int_Input> answerInput;
	std::unique_ptr<Fl_Box> statusDisplay;
	std::unique_ptr<Fl_Box> titleBox;
	std::unique_ptr<Fl_Box> statsBox;

	// 设置窗口和组件
	std::unique_ptr<Fl_Window> settingsWindow;
	std::vector<Fl_Check_Button*> operatorChecks;
	std::unique_ptr<Fl_Choice> digitChoice;
	std::unique_ptr<Fl_Int_Input> questionInput;
	std::unique_ptr<Fl_Choice> langChoice;

	// 菜单栏
	std::unique_ptr<Fl_Menu_Bar> menuBar;

	// 练习状态
	PracticeSettings settings;
	int currentAnswer = 0;
	int correctCount = 0;
	int totalAttempts = 0;
	bool practiceActive = false;
	std::map<std::string, std::string> translations;

	// 创建主窗口
	void createMainWindow() {
		mainWindow = std::make_unique<Fl_Window>(500, 400, translate("Math Practice"));
		mainWindow->color(fl_rgb_color(240, 240, 240));
		mainWindow->size_range(400, 300);
		mainWindow->resizable(*mainWindow);
		mainWindow->begin();

		// 创建标题
		titleBox = std::make_unique<Fl_Box>(0, 0, 500, 60, translate("Math Practice"));
		titleBox->box(FL_FLAT_BOX);
		titleBox->color(fl_rgb_color(52, 152, 219));
		titleBox->labelcolor(FL_WHITE);
		titleBox->labelfont(FL_HELVETICA_BOLD);
		titleBox->labelsize(24);
		titleBox->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);

		// 创建进度条
		progressBar = new GradientProgress(50, 80, 400, 25);
		progressBar->minimum(0);
		progressBar->maximum(1);

		// 创建算式显示
		equationDisplay = std::make_unique<Fl_Box>(50, 120, 400, 70);
		equationDisplay->box(FL_FLAT_BOX);
		equationDisplay->color(FL_WHITE);
		equationDisplay->labelfont(FL_HELVETICA_BOLD);
		equationDisplay->labelsize(36);
		equationDisplay->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);

		// 创建答案输入框
		answerInput = std::make_unique<Fl_Int_Input>(150, 210, 200, 45);
		answerInput->callback(answerCallback, this);
		answerInput->when(FL_WHEN_ENTER_KEY);
		answerInput->textsize(24);
		answerInput->align(FL_ALIGN_CENTER);
		answerInput->color(FL_WHITE);

		// 创建状态显示
		statusDisplay = std::make_unique<Fl_Box>(50, 270, 400, 30);
		statusDisplay->box(FL_FLAT_BOX);
		statusDisplay->color(fl_rgb_color(240, 240, 240));
		statusDisplay->labelfont(FL_HELVETICA_BOLD);
		statusDisplay->labelsize(18);
		statusDisplay->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);

		// 创建统计显示
		statsBox = std::make_unique<Fl_Box>(50, 310, 400, 30);
		statsBox->box(FL_FLAT_BOX);
		statsBox->color(fl_rgb_color(240, 240, 240));
		statsBox->labelfont(FL_HELVETICA);
		statsBox->labelsize(14);
		statsBox->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);

		// 创建控制按钮
		FlatButton* settingsBtn = new FlatButton(50, 350, 100, 30, translate("Settings"));
		settingsBtn->callback(settingsCallback, this);

		FlatButton* startBtn = new FlatButton(180, 350, 100, 30, translate("Start"));
		startBtn->callback(startCallback, this);

		FlatButton* quitBtn = new FlatButton(310, 350, 100, 30, translate("Quit"));
		quitBtn->callback(quitCallback, this);

		mainWindow->end();
	}

	// 创建设置窗口
	void createSettingsWindow() {
		settingsWindow = std::make_unique<Fl_Window>(400, 400, translate("Practice Settings"));
		settingsWindow->color(fl_rgb_color(250, 250, 250));
		settingsWindow->resizable(*settingsWindow);
		settingsWindow->begin();

		Fl_Box* settingsTitle = new Fl_Box(10, 10, 380, 30, translate("Practice Settings"));
		settingsTitle->labelfont(FL_HELVETICA_BOLD);
		settingsTitle->labelsize(18);
		settingsTitle->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

		// 运算符选择
		Fl_Box* opLabel = new Fl_Box(20, 50, 360, 25, translate("Operators:"));
		opLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

		operatorChecks.push_back(new Fl_Check_Button(40, 80, 150, 25, translate("Addition")));
		operatorChecks.push_back(new Fl_Check_Button(40, 110, 150, 25, translate("Subtraction")));
		operatorChecks.push_back(new Fl_Check_Button(40, 140, 150, 25, translate("Multiplication")));
		operatorChecks.push_back(new Fl_Check_Button(40, 170, 150, 25, translate("Division")));

		// 默认选中所有运算符
		for (auto& cb : operatorChecks) {
			cb->value(1);
			cb->down_box(FL_DOWN_BOX);
		}

		// 位数选择
		Fl_Box* digitLabel = new Fl_Box(20, 200, 360, 25, translate("Number of Digits:"));
		digitLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

		digitChoice = std::make_unique<Fl_Choice>(40, 230, 150, 25);
		digitChoice->add(translate("1 digit (0-9)"));
		digitChoice->add(translate("2 digits (10-99)"));
		digitChoice->add(translate("3 digits (100-999)"));
		digitChoice->value(1); // 默认2位数

		// 题目数量
		Fl_Box* questionLabel = new Fl_Box(20, 260, 360, 25, translate("Number of Questions:"));
		questionLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

		questionInput = std::make_unique<Fl_Int_Input>(40, 290, 100, 25);
		questionInput->value("10");

		// 语言选择
		Fl_Box* langLabel = new Fl_Box(20, 320, 360, 25, translate("Language:"));
		langLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

		langChoice = std::make_unique<Fl_Choice>(40, 350, 150, 25);
		langChoice->add(translate("English"));
		langChoice->add(translate("Chinese"));
		langChoice->value(0);

		// 按钮
		FlatButton* saveBtn = new FlatButton(150, 390, 100, 30, translate("Save"));
		saveBtn->callback(saveSettingsCallback, this);

		settingsWindow->end();
	}

	// 创建菜单栏
	void createMenuBar() {
		menuBar = std::make_unique<Fl_Menu_Bar>(0, 0, 500, 25);
		menuBar->add(translate("File/Settings"), FL_COMMAND + 's', settingsCallback, this);
		menuBar->add(translate("File/Start Practice"), FL_COMMAND + 'p', startCallback, this);
		menuBar->add(translate("File/Quit"), FL_COMMAND + 'q', quitCallback, this);
		menuBar->add(translate("Help/About"), 0, aboutCallback, this);
	}

	// 初始化翻译
	void initTranslations() {
		// 英文翻译
		translations["Math Practice"] = "Math Practice";
		translations["Practice Settings"] = "Practice Settings";
		translations["Operators:"] = "Operators:";
		translations["Addition"] = "Addition";
		translations["Subtraction"] = "Subtraction";
		translations["Multiplication"] = "Multiplication";
		translations["Division"] = "Division";
		translations["Number of Digits:"] = "Number of Digits:";
		translations["1 digit (0-9)"] = "1 digit (0-9)";
		translations["2 digits (10-99)"] = "2 digits (10-99)";
		translations["3 digits (100-999)"] = "3 digits (100-999)";
		translations["Number of Questions:"] = "Number of Questions:";
		translations["Language:"] = "Language:";
		translations["English"] = "English";
		translations["Chinese"] = "Chinese";
		translations["Settings"] = "Settings";
		translations["Start"] = "Start";
		translations["Quit"] = "Quit";
		translations["Save"] = "Save";
		translations["File"] = "File";
		translations["Help"] = "Help";
		translations["About"] = "About";
		translations["Please enter answer!"] = "Please enter answer!";
		translations["Correct!"] = "Correct!";
		translations["Wrong, try again"] = "Wrong, try again";
		translations["Practice started!"] = "Practice started!";
		translations["Practice completed!"] = "Practice completed!";
		translations["Score: %d/%d"] = "Score: %d/%d";
		translations["Accuracy: %.1f%%"] = "Accuracy: %.1f%%";
		translations["No operators selected!"] = "No operators selected!";
		translations["Math Trainer"] = "Math Trainer";

		// 中文翻译
		translations["Math Practice_zh"] = "速算练习";
		translations["Practice Settings_zh"] = "练习设置";
		translations["Operators:_zh"] = "运算符:";
		translations["Addition_zh"] = "加法";
		translations["Subtraction_zh"] = "减法";
		translations["Multiplication_zh"] = "乘法";
		translations["Division_zh"] = "除法";
		translations["Number of Digits:_zh"] = "数字位数:";
		translations["1 digit (0-9)_zh"] = "1位数 (0-9)";
		translations["2 digits (10-99)_zh"] = "2位数 (10-99)";
		translations["3 digits (100-999)_zh"] = "3位数 (100-999)";
		translations["Number of Questions:_zh"] = "题目数量:";
		translations["Language:_zh"] = "语言:";
		translations["English_zh"] = "英文";
		translations["Chinese_zh"] = "中文";
		translations["Settings_zh"] = "设置";
		translations["Start_zh"] = "开始";
		translations["Quit_zh"] = "退出";
		translations["Save_zh"] = "保存";
		translations["File_zh"] = "文件";
		translations["Help_zh"] = "帮助";
		translations["About_zh"] = "关于";
		translations["Please enter answer!_zh"] = "请输入答案!";
		translations["Correct!_zh"] = "✓ 正确!";
		translations["Wrong, try again_zh"] = "✗ 错误，请重试";
		translations["Practice started!_zh"] = "练习开始!";
		translations["Practice completed!_zh"] = "练习完成!";
		translations["Score: %d/%d_zh"] = "得分: %d/%d";
		translations["Accuracy: %.1f%%_zh"] = "正确率: %.1f%%";
		translations["No operators selected!_zh"] = "未选择运算符!";
		translations["Math Trainer_zh"] = "速算训练";
	}

	// 翻译函数
	const char* translate(const char* key) {
		std::string langSuffix = (settings.lang == CHINESE) ? "_zh" : "";
		std::string fullKey = std::string(key) + langSuffix;

		if (translations.find(fullKey) != translations.end()) {
			return translations[fullKey].c_str();
		}
		return key;
	}

	// 更新UI语言
// 更新UI语言
	void updateUILanguage() {
		// 更新主窗口
		mainWindow->label(translate("Math Practice"));
		titleBox->label(translate("Math Trainer"));

		// 更新按钮 - 使用FLTK的组遍历方法
		Fl::lock();
		Fl_Group* g = static_cast<Fl_Group*>(mainWindow.get());
		for (int i = 0; i < g->children(); i++) {
			Fl_Widget* w = g->child(i);
			if (Fl_Button* btn = dynamic_cast<Fl_Button*>(w)) {
				if (strcmp(btn->label(), "Settings") == 0) btn->label(translate("Settings"));
				else if (strcmp(btn->label(), "Start") == 0) btn->label(translate("Start"));
				else if (strcmp(btn->label(), "Quit") == 0) btn->label(translate("Quit"));
			}
		}

		// 更新状态和统计
		if (practiceActive) {
			updateStats();
		}
		else {
			statusDisplay->label(translate("Practice started!"));
		}

		// 重绘窗口
		mainWindow->redraw();
		Fl::unlock();
	}

	// 生成随机数
	int generateRandomNumber(int digits) {
		int min = (digits == 1) ? 0 : std::pow(10, digits - 1);
		int max = std::pow(10, digits) - 1;
		return min + rand() % (max - min + 1);
	}

	// 生成随机算式
	void generateEquation() {
		if (settings.operators.empty()) {
			statusDisplay->label(translate("No operators selected!"));
			statusDisplay->color(FL_RED);
			return;
		}

		int digits = settings.minDigits;
		if (settings.maxDigits > settings.minDigits) {
			digits = settings.minDigits + rand() % (settings.maxDigits - settings.minDigits + 1);
		}

		int a = generateRandomNumber(digits);
		int b = generateRandomNumber(digits);

		// 随机选择运算符
		Operator op = settings.operators[rand() % settings.operators.size()];

		std::ostringstream oss;
		switch (op) {
		case ADD:
			currentAnswer = a + b;
			oss << a << " + " << b << " = ?";
			break;
		case SUB:
			// 确保结果为正数
			if (a < b) std::swap(a, b);
			currentAnswer = a - b;
			oss << a << " - " << b << " = ?";
			break;
		case MUL:
			currentAnswer = a * b;
			oss << a << " × " << b << " = ?";
			break;
		case DIV:
			// 确保整除
			if (b == 0) b = 1;
			int divisor = b;
			int quotient = 1 + rand() % 10; // 1-10
			a = divisor * quotient;
			currentAnswer = quotient;
			oss << a << " ÷ " << divisor << " = ?";
			break;
		}

		equationDisplay->label(oss.str().c_str());
		equationDisplay->redraw();
	}

	// 更新统计信息
	void updateStats() {
		std::ostringstream oss;
		float accuracy = (totalAttempts > 0) ? (static_cast<float>(correctCount) / totalAttempts * 100) : 0;
		oss << translate("Score: %d/%d") << " | "
			<< translate("Accuracy: %.1f%%");

		char buf[128];
		snprintf(buf, sizeof(buf), oss.str().c_str(), correctCount, settings.questions, accuracy);
		statsBox->copy_label(buf);
		statsBox->redraw();
	}

	// 检查答案
	void checkAnswer() {
		if (!practiceActive) return;

		const char* value = answerInput->value();

		// 检查输入是否为空
		if (value == nullptr || value[0] == '\0') {
			statusDisplay->label(translate("Please enter answer!"));
			statusDisplay->color(FL_YELLOW);
			statusDisplay->redraw();
			return;
		}

		totalAttempts++;
		int userAnswer = atoi(value);

		if (userAnswer == currentAnswer) {
			correctCount++;

			// 更新进度条
			float progress = static_cast<float>(correctCount) / settings.questions;
			progressBar->value(progress);

			// 检查是否完成
			if (correctCount >= settings.questions) {
				std::ostringstream oss;
				oss << translate("Practice completed!") << "\n"
					<< translate("Score: %d/%d") << "\n"
					<< translate("Accuracy: %.1f%%");

				char buf[256];
				float accuracy = (static_cast<float>(correctCount) / totalAttempts) * 100;
				snprintf(buf, sizeof(buf), oss.str().c_str(), correctCount,
					settings.questions, accuracy);

				fl_message_title(translate("Practice completed!"));
				fl_message(buf);
				practiceActive = false;
				return;
			}

			// 更新状态
			statusDisplay->label(translate("Correct!"));
			statusDisplay->color(FL_GREEN);

			// 生成新算式
			generateEquation();
		}
		else {
			// 错误处理
			statusDisplay->label(translate("Wrong, try again"));
			statusDisplay->color(FL_RED);
		}

		// 更新统计
		updateStats();

		// 清空输入框并聚焦
		answerInput->value("");
		answerInput->take_focus();
		statusDisplay->redraw();
	}

	// 开始练习
	void startPractice() {
		practiceActive = true;
		correctCount = 0;
		totalAttempts = 0;
		progressBar->value(0);
		statusDisplay->color(fl_rgb_color(240, 240, 240));
		statusDisplay->label(translate("Practice started!"));
		updateStats();
		generateEquation();
		answerInput->take_focus();
	}

	// 保存设置
	void saveSettings() {
		// 获取运算符设置
		settings.operators.clear();
		if (operatorChecks[0]->value()) settings.operators.push_back(ADD);
		if (operatorChecks[1]->value()) settings.operators.push_back(SUB);
		if (operatorChecks[2]->value()) settings.operators.push_back(MUL);
		if (operatorChecks[3]->value()) settings.operators.push_back(DIV);

		// 获取位数设置
		int digitChoiceValue = digitChoice->value();
		settings.minDigits = digitChoiceValue + 1;
		settings.maxDigits = digitChoiceValue + 1;

		// 获取题目数量
		const char* questionValue = questionInput->value();
		if (questionValue && questionValue[0] != '\0') {
			settings.questions = atoi(questionValue);
			if (settings.questions < 1) settings.questions = 10;
		}

		// 获取语言设置
		settings.lang = (langChoice->value() == 0) ? ENGLISH : CHINESE;

		// 更新UI语言
		updateUILanguage();

		settingsWindow->hide();
	}

	// 静态回调函数
	static void answerCallback(Fl_Widget* w, void* data) {
		MathPracticeApp* app = static_cast<MathPracticeApp*>(data);
		app->checkAnswer();
	}

	static void settingsCallback(Fl_Widget* w, void* data) {
		MathPracticeApp* app = static_cast<MathPracticeApp*>(data);
		app->settingsWindow->show();
	}

	static void startCallback(Fl_Widget* w, void* data) {
		MathPracticeApp* app = static_cast<MathPracticeApp*>(data);
		app->startPractice();
	}

	static void quitCallback(Fl_Widget* w, void* data) {
		exit(0);
	}

	static void saveSettingsCallback(Fl_Widget* w, void* data) {
		MathPracticeApp* app = static_cast<MathPracticeApp*>(data);
		app->saveSettings();
	}

	static void aboutCallback(Fl_Widget* w, void* data) {
		MathPracticeApp* app = static_cast<MathPracticeApp*>(data);
		fl_message_title(app->translate("About"));
		fl_message("Math Trainer\nVersion 1.0\n\nA responsive math practice application");
	}

public:
	MathPracticeApp() {
		// 初始化随机数种子
		srand(static_cast<unsigned>(time(0)));

		// 初始化翻译
		initTranslations();

		// 创建窗口
		createMainWindow();
		createSettingsWindow();

		// 创建菜单
		createMenuBar();

		// 默认设置
		settings.operators = { ADD, SUB, MUL, DIV };
		settings.minDigits = 2;
		settings.maxDigits = 2;
		settings.questions = 10;
		settings.lang = ENGLISH;

		// 初始状态
		equationDisplay->label(translate("Press Start to begin practice"));
		statusDisplay->label("");
		updateStats();
	}

	void run() {
		mainWindow->show();
		Fl::run();
	}
};

int main() {
	// 设置更美观的字体
	Fl::set_font(FL_HELVETICA, "Arial");

	MathPracticeApp app;
	app.run();
	return 0;
}