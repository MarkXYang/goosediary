package io.github.markxyang.goosediary

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.viewModels
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import io.github.markxyang.goosediary.ui.DiaryViewModel
import io.github.markxyang.goosediary.ui.GooseDiaryApp
import io.github.markxyang.goosediary.ui.GooseDiaryTheme

class MainActivity : ComponentActivity() {
    private val viewModel: DiaryViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            val themeMode by viewModel.themeMode.collectAsState()
            GooseDiaryTheme(themeMode = themeMode) {
                GooseDiaryApp(vm = viewModel)
            }
        }
    }

    override fun onStop() {
        super.onStop()
        viewModel.lockIfEnabled()
    }
}
